// Regression tests for issue #9516 — a fresh METHOD-REFERENCE cell evaluated
// BEFORE a later operand/argument that THROWS is never released (§27.6,
// §27.7.1, §28.3 *Exception-path discharge*, §28.9, v0.360).
//
// THE DEFECT.
//
// §27.6 (v0.360) forms a method reference used as a FUNCTION VALUE as a fresh
// closure cell, and §28.9 (v0.360) puts that cell under the runtime's
// lifetime:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the cell a method reference forms is a +1 the CONSUMER must discharge
// exactly once.
//
// Every discharge site the compiler has for such a cell sits AFTER the
// evaluation of the whole expression:
//
//   * the §27.7.1 comparison (`P = g`, `P <> g`) discharges the operand's
//     cell after the comparison (#9386);
//   * the CALL SITE discharges a call-bounded argument's cell after the call
//     (§28.14, #1073);
//   * the SCOPE-END release discharges a local's cell at the scope's end
//     (§28.9).
//
// NONE of them runs when a LATER evaluation of the same expression THROWS:
// control leaves the expression before the comparison / before the callee is
// entered, so the cell is orphaned and leaks. §28.3's *Exception-path
// discharge* is the rule that leak violates — "the compiler treats every
// owned local and owned parameter as if it were wrapped in an implicit
// try/finally … Exceptions therefore do not produce leaks."
//
// MEASURED on the base (r30-c1 @ 1ba97aa6e), `bezelc --sanitize=address`
// (LeakSanitizer at exit), the issue's own repro over 200 iterations:
//
//   `P = Boom()`      (a comparison whose RIGHT operand throws) -> "SUMMARY:
//     AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."  (200 x
//     64 B)
//   `Two(P, Boom())`  (a call whose SECOND argument throws)  -> 12800 B / 200
//   `new H(P, Boom())` (a constructor argument list)        -> 12800 B / 200
//   `Two(o.M, Boom())` (a BOUND reference: cell + env)      -> 14400 B / 400
//
// The program's own OUTPUT was correct throughout (the cell works; only its
// lifetime was wrong): every iteration's exception was caught and counted.
//
// THE FIX. The producer cell is ARMED for the unwind path across the span in
// which a LATER evaluation may raise: the same cleanup block the call site's
// own exception-edge release uses (`closureArgUnwindCleanup`) is installed as
// the unwind target for that span. The block's only predecessors are the
// unwind edges emitted while it is installed, and the normal-path discharge
// is emitted in the pending check's `cont` block — the two are mutually
// exclusive, so the cell is released EXACTLY ONCE on either edge.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT
// be the oracle here: it does not run the AddressSanitizer pass over the
// generated module (only `runAotChecked` sets `opts.sanitizeAddress`), so the
// leak would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9386 rows (tests/
// codegen/method_reference_closure_release_9386_test.cpp) use the checked
// oracle, and lane-contract §5 requires it for disposal/ownership work. The
// rows LOOP (200 iterations inside the program), so the leak cannot hide under
// the sanitizer's noise.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The program under test: `members` is the class's extra members and
// `mainBody` the body of `Main`. Every row loops 200 times, so the leak
// cannot hide under the sanitizer's noise.
std::string program(const std::string& members, const std::string& mainBody) {
    return R"BZL(
module M;
public class Program
)BZL" + members + R"BZL(
  public static method Main(): int
)BZL" + mainBody + R"BZL(
  end Main;
end Program;
)BZL";
}

// The STATIC method reference — §27.6's "a static method reference to `M`",
// which captures no receiver — the SECOND static method reference the
// non-throwing control uses, and the method that throws.
const char* kStaticMember =
    "  static method P(i: int): int => i;\n"
    "  static method G(i: int): int => i + 1;\n"
    "  static method Boom(): (int) -> int\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n";

// The BOUND instance-method reference (§27.6: "the instance is captured at
// formation"), whose cell carries the receiver-capture env (72 B per
// formation, not 64 B).
const char* kInstanceMember =
    "  method M(i: int): int => i;\n"
    "  static method Boom(): (int) -> int\n"
    "    throw new Exception(\"boom\");\n"
    "  end Boom;\n";

// The callee whose FIRST argument is the producer and whose SECOND argument
// throws. Its formals are plain (call-bounded, §28.14) function-typed
// parameters, so the call site owns the producer's +1 and releases it after
// the call — which is exactly the release the throw edge skips.
const char* kTwoCallee =
    "  static method Two(a: (int) -> int, b: (int) -> int): int\n"
    "    return a(1) + b(2);\n"
    "  end Two;\n";

// The callee whose FIRST formal is a §28.14 STORAGE-BOUNDED (`scoped`)
// formal: the callee may STORE the callback, so the cell is still the
// caller's to discharge when the callee returns (#5611) — the call site's
// release of it at the call's end is the release a throw edge skips.
const char* kScopedCallee =
    "  method Three(scoped a: (int) -> int, b: (int) -> int): int\n"
    "    return a(1);\n"
    "  end Three;\n";

// The class whose CONSTRUCTOR takes the producer as its first argument and a
// throwing expression as its second.
const char* kHolderClass =
    "  public class Holder\n"
    "    public constructor(a: (int) -> int, b: (int) -> int)\n"
    "    end constructor;\n"
    "  end Holder;\n";

// The body that catches the exception and counts the caught iterations: the
// §28.3 *Exception-path discharge*'s own shape — the exception is CAUGHT, so
// the loop continues, and the cell formed before the throw must be gone by
// the time the next iteration begins.
std::string caughtLoop(const std::string& statement) {
    return "    var c := 0;\n"
           "    for var i in 0 ..< 200 do\n"
           "      try\n"
           "        " + statement + "\n"
           "      catch\n"
           "        var e: Exception => do c := c + 1; end,\n"
           "      end try;\n"
           "    end for;\n"
           "    Console.WriteLine(c);\n"
           "    return 0;\n";
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: a STATIC method reference as the LEFT
// operand of `=`, whose RIGHT operand throws. The comparison never runs, so
// the cell the reference formed is orphaned. Every iteration's exception is
// caught and counted, so the program prints 200.
//
// RED on the base: 12800 B leaked in 200 allocations (one 64 B cell per
// iteration). GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           issue_repro_comparison_left_operand_is_released_spec_27_7_1) {
    expectClean(
        runAotChecked(program(kStaticMember,
                              caughtLoop("if P = Boom() then c := c + 100; end if;"))),
        0, "200\n");
}

// ===========================================================================
// ROW 2 — the OTHER comparison operator: `<>` instead of `=`. Same shape, the
// other §27.7.1 spelling.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           neq_comparison_left_operand_is_released_spec_27_7_1) {
    expectClean(
        runAotChecked(program(kStaticMember,
                              caughtLoop("if P <> Boom() then c := c + 100; end if;"))),
        0, "200\n");
}

// ===========================================================================
// ROW 3 — the CALL spelling: the producer is the FIRST argument and the
// SECOND argument throws. The callee is never entered, so the call site's
// release of the call-bounded argument (§28.14) never runs.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           call_argument_producer_is_released_spec_28_3) {
    expectClean(
        runAotChecked(program(std::string(kStaticMember) + kTwoCallee,
                              caughtLoop("c := c + Two(P, Boom());"))),
        0, "200\n");
}

// ===========================================================================
// ROW 4 — the CONSTRUCTOR-ARGUMENT spelling: the producer is the first
// argument of a `new` and the second argument throws. The constructor is
// never entered, so nothing discharges the cell.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           constructor_argument_producer_is_released_spec_28_3) {
    expectClean(
        runAotChecked(program(std::string(kStaticMember) + kHolderClass,
                              caughtLoop("var h := new Holder(P, Boom());"))),
        0, "200\n");
}

// ===========================================================================
// ROW 5 — the BOUND instance-method reference (`o.M`), whose cell carries
// the receiver-capture env (72 B per formation, not 64 B). §27.6: "the
// instance is captured at formation".
//
// RED on the base: 14400 B leaked in 400 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           bound_ref_call_argument_is_released_spec_28_3) {
    const std::string body =
        "    var c := 0;\n"
        "    var o := new Program();\n"
        "    for var i in 0 ..< 200 do\n"
        "      try\n"
        "        c := c + Two(o.M, Boom());\n"
        "      catch\n"
        "        var e: Exception => do c := c + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(c);\n"
        "    return 0;\n";
    expectClean(
        runAotChecked(program(std::string(kInstanceMember) + kTwoCallee, body)),
        0, "200\n");
}

// ===========================================================================
// ROW 6 — the FUNCTION-VALUE INVOKE path: the callee is not named but READ
// from a function-typed local, so the call is built by the function-value
// dispatch (`lowerCallDispatch`), not by the method-call path. That path
// builds its OWN argument list and never reaches `buildOrderedArgs`, so it
// needs its own arming — this row is what pins it.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
//
// The local `f` holds a cell of its own (the method reference `Two`), and that
// cell is NOT part of this leak: the try-block's scope-end release
// (§28.9) discharges it on the unwind edge, so exactly ONE cell per iteration
// leaked — the producer argument's.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           function_value_invoke_producer_is_released_spec_28_3) {
    expectClean(
        runAotChecked(program(std::string(kStaticMember) + kTwoCallee,
                              caughtLoop("var f: ((int) -> int, (int) -> int) -> int := Two;\n"
                                         "        c := c + f(P, Boom());"))),
        0, "200\n");
}

// ===========================================================================
// ROW 7 — the `scoped`-FORMAL path: a §28.14 storage-bounded formal (the
// callee may STORE the callback) still leaves the cell the caller's to
// discharge — the caller owns it when the callee returns and releases it at
// the call's end (#5611). The callee is never entered here, so that release
// never runs.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           scoped_formal_call_argument_is_released_spec_28_3) {
    const std:: string body =
        "    var c := 0;\n"
        "    var o := new Program();\n"
        "    for var i in 0 ..< 200 do\n"
        "      try\n"
        "        c := c + o.Three(P, Boom());\n"
        "      catch\n"
        "        var e: Exception => do c := c + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(c);\n"
        "    return 0;\n";
    expectClean(
        runAotChecked(program(std::string(kStaticMember) + kScopedCallee, body)),
        0, "200\n");
}

// ===========================================================================
// ROW 8 — the BOUNDARY CONTROL: the SAME call with a NON-throwing second
// argument. Both arguments are producer method references, so the call site
// releases TWO cells after the call (§28.14) — the arming must release
// neither of them.
//
// GREEN on the base and with the fix (it pins the boundary, not the bug). It
// is RED under a plausible wrong fix (one that releases the producer's cell
// on BOTH edges — e.g. one that keeps the arming installed across the call,
// or one that releases the cell at the end of the argument list as well):
// the cells' reference counts would reach 0 at the call's end and go
// NEGATIVE at the second release, which the runtime's §28.9 over-release
// check reports.
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           non_throwing_twin_is_clean_spec_28_9) {
    const std::string body =
        "    var c := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      c := c + Two(P, G);\n"
        "    end for;\n"
        "    Console.WriteLine(c);\n"
        "    return 0;\n";
    expectClean(
        runAotChecked(program(std::string(kStaticMember) + kTwoCallee, body)),
        0, "800\n");
}

// ===========================================================================
// ROW 9 — the BOUNDARY CONTROL: the throwing operand FIRST. The producer is
// the RIGHT operand of the comparison, so it is evaluated only AFTER the
// throw — it never forms a cell, and nothing may release one.
//
// GREEN on the base and with the fix (it pins the boundary, not the bug).
// ===========================================================================
BEZEL_TEST(method_reference_cell_exception_release_9516,
           throw_first_operand_is_clean_spec_28_9) {
    expectClean(
        runAotChecked(program(kStaticMember,
                              caughtLoop("if Boom() <> P then c := c + 100; end if;"))),
        0, "200\n");
}
