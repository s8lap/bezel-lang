// Regression tests for issue #9577 — a `??` join whose LEFT arm is a
// CLOSURE-RETURNING CALL leaked that call's 64 B closure cell.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §28.3.4 (v0.360) *Producers*, the `a ?? b` row: the result is "the
//     **meet** of the ownership states of `a` and `b`" per K7 — "owned ⊓
//     owned = **owned**, exactly one arm's value produced and discharged".
//   * §7.7 (v0.360): "the right operand is evaluated only when the left
//     operand's value is `null`"; a LEFT operand of non-nullable type is never
//     null, so the right operand never runs and no operand's value is ever
//     produced and then discarded.
//   * §28.9 (v0.360): "Runtime management governs the *function value itself*
//     — the heap-allocated closure object that backs it" — so every reference
//     to that object is given back exactly once, by the holder that took it.
//   * §27.5 (v0.360): a call to a callee whose declared return is a function
//     type hands the caller the callee's single +1 on the returned closure.
//
// THE DEFECT.
//
//     var r: ((int) -> int)? := Mk() ?? G;      // Mk(): (int) -> int
//
// `isPlusOneClosureProducer`'s `??` arm classified the JOIN with the LEFT
// arm's `isPlusOneClosureProducer` ALONE, while the discharge sites (the
// local-binding walk, `isCoalescedClosureTransfer`) read the UNION with
// `isUserMethodClosureReturnCall` / `isLambdaClosureReturnCall`. So a LEFT arm
// that is a closure-returning CALL left the join "not a producer", the
// receiving local never armed its scope-end release, and the call's cell leaked.
//
// MEASURED on the base (`r30-c1` @ b0362a161 less this fix, the issue's own
// repro over 200 iterations, `bezelc --sanitize=address`): "SUMMARY:
// AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)".
//
// THE FIX admits the closure-returning-call LEFT arm by the same per-arm
// nullability argument as a method reference: a function-typed non-nullable
// declared return is never null (the RIGHT arm is dead code, §7.7); a call
// whose declared type is NULLABLE is admitted only when the RIGHT arm is a
// producer too, so a borrowed right arm is never released.
//
// ORACLE. `runAotChecked` (ASan over the generated module, LeakSanitizer at
// exit). Every row loops 200 times.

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

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro, verbatim from #9577's body.
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_coalesce_left_arm_release_9577,
           issue_repro_closure_returning_call_left_arm_spec_28_3_4) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): (int) -> int => lambda(x: int) => x + 3;
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      var r: ((int) -> int)? := Mk() ?? G;
      if r = null then c := c + 1; end if;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "0\n");
}

// ===========================================================================
// ROW 2 — the LAMBDA-typed-local twin (`isLambdaClosureReturnCall`): the left
// arm is a call through a lambda local whose result is a function. The cell
// the lambda's body minted is the join's value. RED on the base. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_coalesce_left_arm_release_9577,
           lambda_local_call_left_arm_spec_28_3_4) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var c := 0;
    var f: () -> (int) -> int := lambda(): (int) -> int => lambda(x: int) => x + 3;
    for var i in 0 ..< 200 do
      var r: ((int) -> int)? := f() ?? G;
      c := c + r!(1);
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "800\n");
}

// ===========================================================================
// ROW 3 — the BORROWED right arm (`Mk() ?? g`, `g` a nullable local): the
// LEFT operand is never null (§7.7), so the right arm never runs and the
// join's value is the call's single +1 on every path. RED on the base (the
// join was not a producer). GREEN with the fix; `g` is never released twice.
// ===========================================================================
BEZEL_TEST(closure_call_coalesce_left_arm_release_9577,
           borrowed_right_arm_is_dead_code_spec_7_7) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): (int) -> int => lambda(x: int) => x + 3;
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var c := 0;
    var g: ((int) -> int)? := null;
    for var i in 0 ..< 200 do
      var r: ((int) -> int)? := Mk() ?? g;
      if r = null then c := c + 1; end if;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "0\n");
}

// ===========================================================================
// ROW 4 — a call whose declared return is NULLABLE, with a PRODUCER right arm:
// "+1 or +1" on every path, so the join is a producer. The callee returns a
// closure here, so the left arm is the join's value; the program prints
// 200 x (1 + 3) = 800. RED on the base. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_coalesce_left_arm_release_9577,
           nullable_returning_call_with_producer_right_arm_spec_28_3_4) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): ((int) -> int)? => lambda(x: int) => x + 3;
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      var r: ((int) -> int)? := Mk() ?? G;
      c := c + r!(1);
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "800\n");
}

// ===========================================================================
// ROW 5 — the BOUNDARY CONTROL: a call whose declared return is NULLABLE and
// which returns null, joined with a BORROWED right arm (`g`, a closure local).
// The LEFT may be null, so the join is "null or +1" only when the right arm is
// a producer; here it is a borrow, so the join is NOT admitted and the local
// receiving it must release nothing of `g`'s.
//
// GREEN on the base. RED under the plausible wrong fix that admits EVERY
// closure-returning-call LEFT arm without the nullability gate: the receiving
// local would release `g`'s cell, which `g`'s own scope-end release frees
// again (an over-release / double free the ASan leg reports).
// ===========================================================================
BEZEL_TEST(closure_call_coalesce_left_arm_release_9577,
           nullable_call_with_borrowed_right_arm_is_not_released_spec_28_3_4) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): ((int) -> int)? => null;
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var c := 0;
    var g: (int) -> int := G;
    for var i in 0 ..< 200 do
      var r: ((int) -> int)? := Mk() ?? g;
      c := c + r!(1);
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "400\n");
}
