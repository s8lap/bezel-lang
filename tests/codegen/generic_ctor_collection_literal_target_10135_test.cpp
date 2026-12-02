// Regression tests for issue #10135 — spec §15.4 "Collection literals" and
// §14.1 "Generic declarations" (v0.361).
//
// THE DEFECT. A COLLECTION LITERAL passed to a GENERIC CONSTRUCTOR's
// parameter arrived EMPTY: the literal's elements were lost and the stored
// collection reported `Count == 0`. The sibling `Array<T>` CONSTRUCTOR form
// (`new Array<int>(2, 500)`) through the very same generic constructor kept
// both elements (`count=2`, `v=500`).
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type: a type
// annotation, or the parameter type of a method call." — and the parameter
// type of `Box<T>`'s constructor at the instantiation `T := Array<int>` IS
// `Array<int>` (§14.1: "An instantiation of a generic declaration is the
// constructed type or constructed member obtained by substituting type
// arguments for its type parameters"), so the literal `[500, 7]` must
// produce an `Array<int>` of TWO elements.
//
// THE LAYER. Semantics already resolved the target type correctly: the
// collection-literal ELEMENT check judges each element against the
// INSTANTIATED element type, so `new Box<Array<int>>(["hello"])` is refused
// with "the collection-literal element has a type that is not implicitly
// convertible to the target type (§5.1)" on the base — the `int` there is
// `Array<int>`'s element type, not the bare type parameter. The defect was in
// CODEGEN: `buildOrderedArgs` materialized a collection-literal argument at
// the formal's DECLARED type — the bare type parameter `T` — and the §4813
// substitution (`calleeFormalSemaSubst_`) covers the CALLEE METHOD's own type
// parameters only, never a CONSTRUCTOR's owning class's. With no §15.4
// target, the materializer returned null and the WHOLE CONSTRUCTION was
// declined: the constructor body never ran and the stored collection stayed
// the default.
//
// MEASURED on the base (r30-c1 @ de4dd02d9), the issue's repro verbatim:
//     lit-count=0
//     ctor-count=2 v=500
// and the constructor's own body did not run at all (a `Console.WriteLine` in
// the constructor body printed nothing).
//
// THE FIX. `lowerNew` now supplies the CONSTRUCTED CLASS's own type-argument
// bindings to the constructor-argument lowering — the same mechanism the
// method-call path uses — so the literal is materialized at the formal's type
// AT THIS INSTANTIATION.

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

// The issue's own repro, VERBATIM (the program text of #10135), plus the
// constructor body marker that shows whether the constructor ran at all.
//
// The `ctor-ran` line is the second half of the diagnosis: on the base the
// construction was DECLINED, so the constructor body never executed. The
// row therefore pins two things at once — the literal's element count (the
// issue's symptom) and the constructor body's execution (the mechanism).
const char* kIssueRepro =
    "module Conf;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) Console.WriteLine(\"ctor-ran\"); _t := t; "
    "end constructor;\n"
    "  public method Get(): T => _t;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var b1 := new Box<Array<int>>([500, 7]);\n"
    "    var a1 := b1.Get();\n"
    "    Console.WriteLine(\"lit-count=\" + a1.Count.ToString());\n"
    "    var b2 := new Box<Array<int>>(new Array<int>(2, 500));\n"
    "    var a2 := b2.Get();\n"
    "    Console.WriteLine(\"ctor-count=\" + a2.Count.ToString() + \" v=\" + "
    "a2[0].ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The 200× loop: each iteration constructs a `Box<Array<int>>` from a
// collection literal, so the materialized collection AND the constructed
// object are allocated 200 times. The row is on the CHECKED oracle
// (tests/README.md: a leak row must be on `runAotChecked` — `runAot` does not
// leak-check, not even under `gate.sh --full`, so a leak row there would
// pass on BOTH sides of its fix).
//
// The printed TOTAL is the value oracle: 200 × 2 elements = 400. On the base
// the construction is declined, so the total is 0 — the row is RED there for
// the VALUE reason as well as the leak reason.
const char* kLoop200 =
    "module Conf;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) _t := t; end constructor;\n"
    "  public method Get(): T => _t;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var b := new Box<Array<int>>([500, 7]);\n"
    "      total := total + b.Get().Count;\n"
    "    end;\n"
    "    Console.WriteLine(\"loop-total=\" + total.ToString());\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (r30-c1 @ de4dd02d9): "lit-count=0" / "ctor-count=2 v=500", and the
// constructor body did not run for the LITERAL construction. Fixed:
// "ctor-ran" / "lit-count=2" / "ctor-ran" / "ctor-count=2 v=500" — both
// constructions run the constructor body.
// ===========================================================================
BEZEL_TEST(generic_ctor_collection_literal_target_10135,
           the_issue_repro_the_literal_keeps_its_elements) {
    JitResult r = runAot(kIssueRepro);
    // BOTH constructions run the constructor body, so `ctor-ran` appears
    // twice: once for the collection-literal construction and once for the
    // `Array<T>`-constructor-form construction. On the BASE the FIRST
    // construction was declined (the literal had no §15.4 target), so the
    // base prints "lit-count=0" and NO first "ctor-ran" — that is the row's
    // RED.
    didNotCrash(r, 0,
                "ctor-ran\n"
                "lit-count=2\n"
                "ctor-ran\n"
                "ctor-count=2 v=500\n");
}

// ===========================================================================
// ROW 2 — THE SAME CONSTRUCTION LOOPED 200×, on the CHECKED oracle.
//
// The literal is materialized at the formal's type at THIS instantiation, so
// the collection IS allocated (the base never allocated it) — the row also
// pins that the materialized temporary and the constructed object are
// disposed EXACTLY ONCE (no leak, no double-free).
// ===========================================================================
BEZEL_TEST(generic_ctor_collection_literal_target_10135,
           loop_200x_is_leak_free_and_keeps_every_element) {
    JitResult r = runAotChecked(kLoop200);
    didNotCrash(r, 0, "loop-total=400\n");
    assertNoLeak(r);
}
