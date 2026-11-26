// Regression tests for issue #9513 — a closure-returning CALL used only as an
// OPERAND of `=` / `<>` (§27.7.1) minted its 64 B closure cell and nothing
// ever released it: one cell leaked per comparison.
//
// THE DEFECT.
//
// §27.5 (v0.360) lets a method return a function value, and §28.9 (v0.360)
// puts a function value's backing object under the runtime's lifetime,
// verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the cell a closure-returning call hands back is a +1 the CALLER owns.
//
// §27.7.1 (v0.360) compares two function-typed values with `=` / `<>`. The
// comparison only READS its operands, so the operand's cell is at its LAST
// USE there — the comparison expression is what discharges it (§28.3.11: an
// unbound temporary "is disposed at the **end of the full expression** in
// which it is produced"). But the comparison arm (`lowerBinary`'s §27.7.1
// `bz_closure_value_equals` arm) discharged only the `isPlusOneClosureProducer`
// set — a lambda literal, a method reference, a property reference — which
// DELIBERATELY declines every `CallExpr` (its own comment: "the callee may
// hand back a function value WITHOUT a fresh +1"). The two narrow recognizers
// that DO know the callee mints exactly +1 were consulted by neither
// comparison site:
//
//   * `isUserMethodClosureReturnCall` — a call to a user-defined,
//     locally-compiled method whose DECLARED return type is a function type
//     (§27.5 / §28.9: the callee mints exactly +1 on return);
//   * `isLambdaClosureReturnCall` — a call through a lambda-typed local or
//     parameter (and the immediately-invoked lambda twin), whose body shape is
//     statically known to mint +1.
//
// MEASURED on the base (r30-c1 @ aba40331b), `bezelc --sanitize=address`
// (LeakSanitizer at exit), over 200 iterations:
//
//   `Mk() = g`    (the call on the LEFT)   -> "SUMMARY: AddressSanitizer:
//     12800 byte(s) leaked in 200 allocation(s)."  (200 x 64 B)
//   `g = Mk()`    (the call on the RIGHT)  -> 12800 B / 200
//   `Mk() <> g`                               -> 12800 B / 200
//   `Mk() = Mk()`  (BOTH operands are calls) -> 25600 B / 400
//   `f() = g`     (a call through a lambda-typed local) -> 12800 B / 200
//   `(lambda(): (int) -> int => ...)() = g` (an IIFE)  -> 12800 B / 200
//   `Mk() = null` (the null-test arm)                   -> 12800 B / 200
//
// The program's own OUTPUT was correct throughout (the cell works; only its
// lifetime was wrong): `Mk() = g` is FALSE (§27.7.1: "A lambda never equals a
// method reference"; and two separately-constructed lambdas are not equal
// either) and `Mk() <> g` is TRUE.
//
// THE FIX. The comparison's operand set is the PRODUCER set — the question
// every other discharge site asks (`isPlusOneClosureProducer`) — plus the
// CONDITIONAL operand (#9257's set, which is seen through the null-forgiving
// `!` and which `isPlusOneClosureProducer` does not peel) — plus the two CALL
// producers above. Both comparison sites (the §27.7.1 function-value arm and
// the null-test arm) ask the SAME question, through one shared lambda, so the
// two halves of the protocol cannot drift apart.
//
// NO OVER-RELEASE. The gate is the OPERAND EXPRESSION'S SHAPE, never its
// value: only a CALL can match the two call recognizers, so a NAMED LOCAL, a
// field, a parameter or an alias — which owns its own reference and discharges
// it at its scope end — can NEVER match, and the comparison cannot double-free
// it. The `f = f` boundary row asserts that.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9386 rows
// (tests/codegen/method_reference_closure_release_9386_test.cpp) use the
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

// The closure-returning METHOD — §27.5's "a method may return a function
// value". Its DECLARED return type is a function type, so the call mints
// exactly +1 for the caller (§28.9) and the caller owns that reference.
const char* kClosureReturningMember =
    "  static method Mk(): (int) -> int => lambda(x: int) => x * 3;\n";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: the closure-returning CALL as the LEFT
// operand of `=`. `Mk() = g` is FALSE (§27.7.1: "A lambda never equals a
// method reference" — and two separately-constructed lambdas are not equal
// either), so the total is 0.
//
// RED on the base: 12800 B leaked in 200 allocations (one 64 B cell per
// comparison). GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           issue_repro_call_left_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kClosureReturningMember,
                                      compareLoop("Mk() = g"))),
                0, "0\n");
}

// ===========================================================================
// ROW 2 — the OTHER operand order: the closure-returning CALL as the RIGHT
// operand of `=`. The operand is lowered on the right here, so the cell the
// call mints is a different value from row 1's — and the base leaked it too
// (12800 B / 200).
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_right_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kClosureReturningMember,
                                      compareLoop("g = Mk()"))),
                0, "0\n");
}

// ===========================================================================
// ROW 3 — `<>` instead of `=`: the same comparison, the other operator.
// `Mk() <> g` is TRUE, so the total is 200.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_neq_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kClosureReturningMember,
                                      compareLoop("Mk() <> g"))),
                0, "200\n");
}

// ===========================================================================
// ROW 4 — BOTH operands are closure-returning calls: `Mk() = Mk()`. Each
// call mints its OWN fresh cell, and each must be discharged once — so the
// base leaked TWO cells per comparison.
//
// `Mk() = Mk()` is FALSE (§27.7.1: "Two separately-constructed lambdas with
// identical source text are *not* equal"), so the total is 0.
//
// RED on the base: 25600 B leaked in 400 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_both_operands_are_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kClosureReturningMember,
                                      compareLoop("Mk() = Mk()"))),
                0, "0\n");
}

// ===========================================================================
// ROW 5 — the LAMBDA-TYPED LOCAL twin: the call goes through a local whose
// type is a function type, so `isLambdaClosureReturnCall` recognises it (the
// lambda's body shape is statically known to mint +1). The lambda-typed local
// `f` owns ITS OWN cell (the scope-end release discharges it); the CALL's
// result is a different, fresh cell and is the comparison's to discharge.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           lambda_local_call_operand_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    var f := lambda(): (int) -> int => lambda(x: int) => x * 3;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if f() = g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program("", body)), 0, "0\n");
}

// ===========================================================================
// ROW 6 — the IMMEDIATELY-INVOKED LAMBDA twin: the callee is a lambda
// literal invoked at its own construction site, so the call's result is a
// fresh closure the caller owns. `isLambdaClosureReturnCall` recognises this
// shape too (#8870 / #8893).
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           iife_call_operand_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if (lambda(): (int) -> int => lambda(x: int) => x * 3)() = g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program("", body)), 0, "0\n");
}

// ===========================================================================
// ROW 7 — the comparison NESTED INSIDE an `if`: the discharge site is the
// comparison, whatever control flow encloses it.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_operand_in_nested_if_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if i >= 0 then\n"
        "        if Mk() = g then t := t + 1; end if;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 8 — the comparison inside a `while`: the loop body's comparison is
// still the last use of the call's cell.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_operand_in_while_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      if Mk() = g then t := t + 1; end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 9 — the comparison as the LEFT operand of an `and`: the `and` reads
// its operands, so the cell's last use is still inside the comparison.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_operand_in_and_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if Mk() = g and g = g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 10 — the comparison as BOTH operands of an `or`: two calls, two fresh
// cells, two discharges.
//
// `Mk() = g or Mk() <> g` is TRUE (the second disjunct), so the total is 200.
//
// RED on the base: 25600 B leaked in 400 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_operand_in_or_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if Mk() = g or Mk() <> g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "200\n");
}

// ===========================================================================
// ROW 11 — the closure the call returns is ALSO STORED ELSEWHERE: the local
// `f` holds the closure `Mk()` returned on an earlier iteration, and the
// comparison's operand is a FRESH call. The comparison must discharge the
// CALL's cell only; the LOCAL's cell stays the local's to release at its
// scope end (§28.9). `Mk() = f` is FALSE (two distinct closure objects),
// so the total is 0.
//
// RED on the base: 12800 B leaked in 200 allocations (the call's cell). GREEN
// with the fix — and GREEN under a wrong fix that released the local's cell
// too, which the runtime's §28.9 over-release check reports.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_operand_with_closure_also_stored_is_released_spec_28_9) {
    const std::string body =
        "    var t := 0;\n"
        "    var f := Mk();\n"
        "    for var i in 0 ..< 200 do\n"
        "      if Mk() = f then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 12 — the BOUNDARY CONTROL: the SAME comparison with a LOCAL on both
// sides. `f = f` compares the same closure instance with itself, so it is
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
BEZEL_TEST(closure_returning_call_operand_release_9513,
           local_operand_is_not_released_spec_28_9) {
    const std::string body =
        "    var t := 0;\n"
        "    var f := Mk();\n"
        "    for var i in 0 ..< 200 do\n"
        "      if f = f then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "200\n");
}

// ===========================================================================
// ROW 13 — the NULL-TEST arm: `Mk() = null` reads only the operand's
// null-ness, so the null test is the call's cell's last use there too.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           call_operand_vs_null_is_released_spec_28_9) {
    const std::string body =
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if Mk() = null then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kClosureReturningMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 14 — the BOUND (instance) method twin: the call goes through a member
// chain — `o.Mk()`, a lambda-returning INSTANCE method (§27.6: "the instance
// is captured at formation"). `isUserMethodClosureReturnCall` recognises it
// too: the callee resolves to the method's MethodSymbol, and the method's
// DECLARED return type is a function type.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_returning_call_operand_release_9513,
           instance_method_call_operand_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    var o := new Program();\n"
        "    for var i in 0 ..< 200 do\n"
        "      if o.Mk() = g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    const std::string members =
        "  method Mk(): (int) -> int => lambda(x: int) => x * 3;\n";
    expectClean(runAotChecked(program(members, body)), 0, "0\n");
}
