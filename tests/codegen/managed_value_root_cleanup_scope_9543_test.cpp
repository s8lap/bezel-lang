// #9543 design note step P0.2 (§28.3.11 and K8, §28.9, v0.363): a full
// expression that no statement encloses gets a root cleanup scope, so its
// temporaries are released at its K8 boundary on BOTH edges.
//
// THE RULE. K8 (spec §28.3, v0.363) lists the full-expression positions:
// "initializers, assignment RHSs, expression statements, a constructor's
// base(…)/this(…) chaining clause (§12.8), …". §28.3.11: an unbound
// temporary "is disposed at the end of the full expression in which it is
// produced", and "When the full expression is instead exited by an exception
// — an operand or argument evaluated later throws before the temporary's
// transfer or consumption point — every already-produced, not-yet-consumed
// unbound owned temporary is disposed during unwinding". §28.9 (v0.363) frees
// a trivial-dispose instance at "the K8 boundary for unbound temporaries",
// and a function value is held only while a location refers to it ("a
// temporary before its K8 boundary").
//
// THE DEFECT PINNED. Before P0.2 a full expression with no enclosing
// statement scope (a field initialiser in the constructor's or $init's body,
// an expression-bodied property getter, a constructor's chaining clause) had
// an empty `disposeStack_`. A function-value temporary there was parked on a
// side list (`protoLooseTemps_`) released only on the normal edge, and a
// cleanup that a lowering registers only while a scope is open (the free of
// a materialised range receiver) was skipped. P0.2 opens a root cleanup scope (`RootCleanupScope`)
// around such an expression and around the chaining clause's arguments.
//
// MEASURED on the parent commit (P0.2's allocator step, the root scope
// absent), the same counts as on r30-c1 278694442:
//   row 1: "SUMMARY: AddressSanitizer: 15200 byte(s) leaked in 600
//          allocation(s)" (the closure, its capture cell and its captured
//          int, once per iteration);
//   row 2: "SUMMARY: AddressSanitizer: 30400 byte(s) leaked in 400
//          allocation(s)" (the materialised range of the field initialiser
//          and of the property getter, once per construction).
// Both rows are green with the root scope.
//
// ORACLE. `runAotChecked` (ASan over the generated module, LSan at exit);
// each row loops 200 times and asserts the program's own stdout. A wrong fix
// that releases the temporary twice (once by the root scope, once by the
// consumer it was forwarded to) is a heap-use-after-free or a refcount
// over-release, which `didNotCrash` reports.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// A chaining clause's arguments are one full expression (K8, §12.8): the
// closure `D.Mk(k)` returns is a temporary of it, and the later argument
// `D.Thr(k)` throws before the chain call begins, so the closure is released
// during unwinding (§28.3.11). Every construction throws; the program prints
// the iteration count.
BEZEL_TEST(codegen_managed_value_root_cleanup_scope_9543,
           chain_clause_function_value_temp_released_when_later_argument_throws_spec_28_3_11) {
    const std::string source =
        "module P;\n"
        "public class Boom: Exception\n"
        "  public constructor() base();\n"
        "  end constructor;\n"
        "end Boom;\n"
        "public class B\n"
        "  public V: int := 0;\n"
        "  public constructor(f: () -> int, x: int)\n"
        "    V := f() + x;\n"
        "  end constructor;\n"
        "end B;\n"
        "public class D: B\n"
        "  public static method Mk(n: int): () -> int\n"
        "    return lambda() => n + 1;\n"
        "  end Mk;\n"
        "  public static method Thr(i: int): int\n"
        "    if i > 0 then\n"
        "      throw new Boom();\n"
        "    end if;\n"
        "    return i;\n"
        "  end Thr;\n"
        "  public constructor(k: int) base(D.Mk(k), D.Thr(k));\n"
        "  end constructor;\n"
        "end D;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    var ok := 0;\n"
        "    while i < 200 do\n"
        "      try\n"
        "        var d := new D(1);\n"
        "        ok := ok + d.V;\n"
        "      catch\n"
        "        Boom => ()\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(i + ok);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectClean(runAotChecked(source), "200\n");
}

// A field initialiser (K8 "initializers", §22.8) run by an explicit
// constructor, and an expression-bodied property getter: each evaluates an
// extension call on a range literal, whose materialised receiver is a
// trivial-dispose temporary freed at the K8 boundary (§28.9). 200
// constructions, each reading the getter once: 200 x (4 + 6).
BEZEL_TEST(codegen_managed_value_root_cleanup_scope_9543,
           field_initializer_and_property_getter_range_receiver_freed_at_boundary_spec_28_9) {
    const std::string source =
        "module P;\n"
        "extension IEnumerable<T>\n"
        "  public method Cnt(): int\n"
        "    var n := 0;\n"
        "    for var x in this do n := n + 1; end for;\n"
        "    return n;\n"
        "  end Cnt;\n"
        "end;\n"
        "public class H\n"
        "  private _f: int := (1..4).Cnt();\n"
        "  public constructor()\n"
        "  end constructor;\n"
        "  public property P: int => (1..6).Cnt();\n"
        "  public method Get(): int => this._f + this.P;\n"
        "end H;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var h := new H();\n"
        "      t := t + h.Get();\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectClean(runAotChecked(source), "2000\n");
}
