// Regression tests for issue #9386 — a METHOD REFERENCE used only as an
// OPERAND of `=` / `<>` (§27.7.1) formed its closure cell and nothing ever
// released it: 64 B leaked per comparison (72 B for a bound reference, whose
// cell carries its receiver-capture env).
//
// THE DEFECT.
//
// §27.6 (v0.360) forms a method reference as a FUNCTION VALUE, and §28.9
// (v0.360) puts a function value's backing object under the runtime's
// lifetime, verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the cell a method reference forms is a +1 the CONSUMER must discharge
// exactly once.
//
// §27.7.1 (v0.360) compares two function-typed values with `=` / `<>` — a
// method reference equals another reference to the same method (same
// receiver, for an instance reference) even though EACH reference formation
// mints a FRESH closure cell, so the comparison is the cell's LAST USE. The
// comparison arm (`lowerBinary`'s §27.7.1 `bz_closure_value_equals` arm)
// compared the two operands and released NEITHER: the +1 the operand formed
// was nobody's to discharge.
//
// The #9257 fix-forward taught that arm to release a producer CONDITIONAL
// operand (`isPlusOneClosureConditionalOperand` — a mixed-arm merge, or a
// both-producer one), and deliberately left the plain producer set (a method
// reference, a lambda literal) out of scope. So `P = g` leaked `P`'s cell.
//
// MEASURED on the base (r30-c1 @ 7e5482078), `bezelc --sanitize=address`
// (LeakSanitizer at exit), the issue's own repro over 200 iterations:
//
//   `P = g`    (static method reference, left)  -> "SUMMARY: AddressSanitizer:
//     12800 byte(s) leaked in 200 allocation(s)."  (200 x 64 B)
//   `g = P`    (static method reference, right) -> 12800 B / 200
//   `P <> g`                                      -> 12800 B / 200
//   `o.M = g`  (BOUND instance reference)       -> "14400 byte(s) leaked in
//     400 allocation(s)."  (200 x (64 B cell + 8 B env))
//   `P = null`                                   -> 12800 B / 200
//
// The program's own OUTPUT was correct throughout (the cell works; only its
// lifetime was wrong): `P = g` is FALSE (§27.7.1: "A lambda never equals a
// method reference") and `P <> g` is TRUE.
//
// THE FIX. The comparison's operand set is the PRODUCER set — the question
// every other discharge site asks (`isPlusOneClosureProducer`) — plus the
// CONDITIONAL operand (#9257's set, which is seen through the null-forgiving
// `!` and which `isPlusOneClosureProducer` does not peel). Both comparison
// sites (the §27.7.1 function-value arm and the null-test arm) ask the SAME
// question, through one shared lambda, so the two halves of the protocol
// cannot drift apart.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT
// be the oracle here: it does not run the AddressSanitizer pass over the
// generated module (only `runAotChecked` sets `opts.sanitizeAddress`), so the
// leak would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9257 row (tests/
// codegen/conditional_mixed_arm_closure_release_9257_test.cpp) uses the
// checked oracle, and lane-contract §5 requires it for disposal/ownership
// work. The rows LOOP (200 iterations inside the program), so the leak cannot
// hide under the sanitizer's noise.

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

// The comparison body's loop: 200 iterations of one comparison, counting the
// iterations on which the comparison held.
std::string compareLoop(const std::string& comparison) {
    return "    var t := 0;\n"
           "    var g := lambda(x: int) => x * 7;\n"
           "    for var i in 0 ..< 200 do\n"
           "      if " + comparison + " then t := t + 1; end if;\n"
           "    end for;\n"
           "    Console.WriteLine(t);\n"
           "    return 0;\n";
}

// The STATIC method reference — §27.6's "a static method reference to `M`",
// which captures no receiver.
const char* kStaticMember =
    "  static method P(i: int): int => i;\n";

// The INSTANCE method the BOUND reference names (§27.6: "the instance is
// captured at formation"), plus the receiver the row binds.
const char* kInstanceMember =
    "  method M(i: int): int => i;\n";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: a STATIC method reference as the LEFT
// operand of `=`. `P = g` is FALSE (§27.7.1: "A lambda never equals a method
// reference"), so the total is 0.
//
// RED on the base: 12800 B leaked in 200 allocations (one 64 B cell per
// comparison). GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_closure_release_9386,
           issue_repro_static_ref_left_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kStaticMember, compareLoop("P = g"))), 0,
                "0\n");
}

// ===========================================================================
// ROW 2 — the OTHER operand order: the static method reference as the RIGHT
// operand of `=`. The operand is lowered on the right here, so the cell the
// reference forms is a different value from row 1's — and the base leaked it
// too (12800 B / 200).
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_closure_release_9386,
           static_ref_right_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kStaticMember, compareLoop("g = P"))), 0,
                "0\n");
}

// ===========================================================================
// ROW 3 — `<>` instead of `=`: the same comparison, the other operator.
// `P <> g` is TRUE, so the total is 200.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_closure_release_9386,
           static_ref_neq_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kStaticMember, compareLoop("P <> g"))), 0,
                "200\n");
}

// ===========================================================================
// ROW 4 — the BOUND instance-method reference (`o.M`), whose cell carries
// the receiver-capture env (72 B per formation, not 64 B). §27.6: "the
// instance is captured at formation — by reference for class- or interface-
// typed receivers". `o.M = g` is FALSE (a lambda never equals a method
// reference), so the total is 0.
//
// RED on the base: 14400 B leaked in 400 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(method_reference_closure_release_9386,
           bound_ref_operand_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    var o := new Program();\n"
        "    for var i in 0 ..< 200 do\n"
        "      if o.M = g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kInstanceMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 5 — the BOUNDARY CONTROL: the SAME comparison with a LOCAL on both
// sides. `g = g` compares the same closure instance with itself, so it is
// TRUE (§27.7.1: "A lambda (closure) value equals only itself — reference
// equality on the closure instance") and the total is 200.
//
// The local owns its cell, and the local's scope-end release discharges it —
// so the comparison must NOT release it as well. This row is RED under a
// plausible wrong fix (one that releases EVERY operand, not only the
// producer ones): the cell's reference count would reach 0 at the
// comparison and go NEGATIVE at the scope end, which the runtime's §28.9
// over-release check reports.
//
// GREEN on the base and with the fix (it pins the boundary, not the bug).
// ===========================================================================
BEZEL_TEST(method_reference_closure_release_9386,
           local_operand_is_not_released_spec_28_9) {
    expectClean(runAotChecked(program("", compareLoop("g = g"))), 0, "200\n");
}
