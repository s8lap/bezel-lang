// Regression tests for issue #10153 — spec §15.4 "Collection literals" and
// §14.1 "Generic declarations" (v0.361).
//
// THE DEFECT. A COLLECTION LITERAL passed to a GENERIC METHOD's parameter —
// where the parameter's type is the RECEIVER's own type parameter `T` — was
// silently materialized against the WRONG target: the literal arrived with
// the wrong element count, and NO diagnostic was printed (exit 0).
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type: a type
// annotation, or the parameter type of a method call." — and here the context
// DOES provide the target type: the receiver is `Box<Array<int>>`, so the
// formal `v: T` has the type `Array<int>` at this call (§14.1: "An
// instantiation of a generic declaration is the constructed type or constructed
// member obtained by substituting type arguments for its type parameters").
// So the literal is well-typed and MUST be materialized as an `Array<int>` of
// THREE elements.
//
// THE LAYER. CODEGEN, not sema. The `#4813` pre-pass (src/codegen/
// LlvmBackend_Calls2.cpp) installs the CALLEE METHOD's own type-parameter
// bindings into `calleeFormalSubstParams_` / `calleeFormalSemaSubst_` — and
// it ran ONLY for a method with its OWN type parameters, so a method of a
// generic class whose formal names the CLASS's own type parameter got NO
// substitution at all. `buildOrderedArgs` then materialized the literal
// against the bare `T`.
//
// MEASURED on the base (the #10135 tip, 0f52cff9c), the issue's repro
// verbatim:
//     count=1
// (the correct answer is `count=3`) — with NO diagnostic.
//
// THE ADMITTING TWIN (the row's positive control). The very same class with
// a NON-generic formal — `class Box` with `method Set(v: Array<int>)` — is
// ADMITTED and prints `count=3` on the base. The generic form must answer the
// same. (The twin is a control, not a gtest row — see the lane contract §7: a
// row that is green on the base pins nothing.)
//
// THE FIX. The `#4813` pre-pass now also installs the RECEIVER's own (the
// owner class's) type-argument bindings, read from the receiver's STATIC
// type (§14.1) — the same mechanism the class-constructor path (#10135) and
// the record-constructor path (#10155) use, so the paths cannot drift.

#include <iostream>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and the EXACT expected output was produced.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's own repro, VERBATIM (the program text of #10153).
const char* kIssueRepro =
    "module M;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) _t := t; end constructor;\n"
    "  public method Get(): T => _t;\n"
    "  public method Set(v: T) _t := v; end Set;\n"
    "end Box;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    var b := new Box<Array<int>>(new Array<int>(1, 1));\n"
    "    b.Set([3, 4, 5]);\n"
    "    Console.WriteLine(\"count=\" + b.Get().Count.ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The 200× loop: each iteration passes a collection literal to the generic
// method's parameter, so the materialized collection is allocated 200 times.
// The row is on the CHECKED oracle (tests/README.md: a leak row must be on
// `runAotChecked` — `runAot` does not leak-check, not even under `gate.sh
// --full`, so a leak row there would pass on BOTH sides of its fix).
//
// The printed TOTAL is the value oracle: 200 × 3 elements = 600. On the base
// the literal is materialized at the wrong target, so the count is 200 × 1 —
// the row is RED there for the VALUE reason as well as the leak reason.
//
// The receiver is built from a COLLECTION LITERAL, not from a `new`
// expression. A `new`-expression temporary handed to a NON-OWNED parameter and
// stored in a NON-OWNED field leaks — a PRE-EXISTING defect, measured on the
// base with the non-generic twin (`new Box(new Array<int>(1, 1))` leaks 116
// bytes in 2 allocations under ASan, and it leaks identically with NO type
// parameter in sight), which this row must not trip over. A literal is
// materialized by the call-argument path, which registers the temporary's
// scope-end disposal (§28.3), so the row measures the row's own defect and
// nothing else.
const char* kLoop200 =
    "module M;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) _t := t; end constructor;\n"
    "  public method Get(): T => _t;\n"
    "  public method Set(v: T) _t := v; end Set;\n"
    "end Box;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    var b := new Box<Array<int>>([1, 1]);\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      b.Set([3, 4, 5]);\n"
    "      total := total + b.Get().Count;\n"
    "    end;\n"
    "    Console.WriteLine(\"loop-total=\" + total.ToString());\n"
    "  end Main;\n"
    "end C;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (the #10135 tip, 0f52cff9c): "count=1" — the literal was materialized
// against the wrong target and the stored collection held ONE element
// instead of three, with NO diagnostic. Fixed: "count=3".
// ===========================================================================
BEZEL_TEST(generic_method_collection_literal_target_10153,
           the_issue_repro_the_literal_keeps_every_element) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, "count=3\n");
}

// ===========================================================================
// ROW 2 — THE SAME CALL LOOPED 200×, on the CHECKED oracle.
//
// The literal is materialized at the parameter's type at THIS instantiation,
// so the collection IS allocated — the row also pins that the materialized
// temporary is disposed EXACTLY ONCE (no leak, no double-free).
// ===========================================================================
BEZEL_TEST(generic_method_collection_literal_target_10153,
           loop_200x_is_leak_free_and_keeps_every_element) {
    JitResult r = runAotChecked(kLoop200);
    didNotCrash(r, 0, "loop-total=600\n");
    assertNoLeak(r);
}
