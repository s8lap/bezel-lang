// Regression rows for #11495 (§6.1, v0.377): the INSTANCE `Abs` of a signed
// integer primitive raises `OverflowException` at its type's minimum value —
// the same verdict the STATIC spelling (`Math.Abs`) gives for the same value.
//
// §6.1 (v0.377), *Integer arithmetic*, QUOTED: "Operators `+`, `-`, `*`, `/`,
// `mod`, unary `-`, `++`, and `--` on integer types are checked for overflow.
// An operation whose mathematical result is not representable in the result
// type raises `OverflowException`." The absolute value of a type's minimum is
// not representable in that type, so the operation is a checked-overflow
// fault there.
//
// THE BUG. The instance spelling computes the result as a sign-select over
// the negation of the receiver, with NO guard for the minimum value.
//
// MEASURED (base `5b51dbbaa`):
//   * `x.Abs()` at `long.MinValue` printed `-9223372036854775808` and exited
//     0 — the NEGATIVE minimum, a value that is not an absolute value at all;
//   * `Math.Abs(x)` at the same value raised
//     `System.OverflowException` — the control that says what the right
//     answer is;
//   * `x.Abs()` at `int.MinValue` printed `-2147483648`, and at
//     `short.MinValue` / `sbyte.MinValue` printed `-32768` / `-128`;
//   * `x.Abs()` at `-5` printed `5` — the control that says the instance
//     spelling is otherwise right, so the GUARD — and not the operation —
//     was what was missing.
//
// THE FIX. The instance spelling now shares the STATIC spelling's guard
// (`codegen/AbsGuard.hpp`'s `absIsMinValue`): the operand is compared with
// the SIGNED minimum of its own width, and the comparison raises
// `OverflowException`. One guard, both spellings, so the two spellings of
// one operation cannot drift apart again.
//
// Cite: spec §6.1 / §17.14 (v0.377).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program runs, and its OUTPUT says the fault was raised.
//
// The observable is the program's own stdout, not the exit status: the
// uncaught-exception channel is stderr (a value the AOT harness does not
// capture), and the exit status alone cannot say WHICH fault was raised.
// The program catches the exception itself, so the row says "the guard
// fired" and not merely "the program did not finish".
bool printsExactly(const std::string& program, const std::string& expected) {
    auto r = runAot(program);
    if (!r.ran) return false;
    if (r.exitCode != 0) return false;
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out == expected;
}

// The program that takes the absolute value of `decl`'s value and reports
// what happened: "overflow" when the guard raised, "value: N" when it did
// not.
std::string absProbe(const std::string& decl) {
    return R"(module M;
import System;
public class Program
  public static method Main(): int
    )" + decl + R"(
    try
      var y := x.Abs();
      Console.WriteLine($"value: {y}");
    catch
      OverflowException => Console.WriteLine("overflow");
    end try;
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

// ===========================================================================
// RED — the instance `Abs` raises at the type's minimum value.
// ===========================================================================

// §6.1: `long.MinValue` — the issue's repro.
// RED on the base: the program printed "value: -9223372036854775808".
BEZEL_TEST(instance_abs_min_value_guard_11495,
           long_min_value_raises_overflow_exception_spec_6_1) {
    BEZEL_EXPECT_TRUE(printsExactly(
        absProbe("var x: long := 0 - 9223372036854775807L - 1;"),
        "overflow"));
}

// §6.1: `int.MinValue` — the same rule at the other width.
// RED on the base: the program printed "value: -2147483648".
BEZEL_TEST(instance_abs_min_value_guard_11495,
           int_min_value_raises_overflow_exception_spec_6_1) {
    BEZEL_EXPECT_TRUE(printsExactly(
        absProbe("var x: int := 0 - 2147483647 - 1;"), "overflow"));
}

// §6.1: `short.MinValue` — the narrower signed width, where the minimum is
// still not representable as its own absolute value.
// RED on the base: the program printed "value: -32768".
BEZEL_TEST(instance_abs_min_value_guard_11495,
           short_min_value_raises_overflow_exception_spec_6_1) {
    BEZEL_EXPECT_TRUE(printsExactly(
        absProbe("var x: short := 0 - 32767 - 1;"), "overflow"));
}

// §6.1: `sbyte.MinValue` — the narrowest signed width.
// RED on the base: the program printed "value: -128".
BEZEL_TEST(instance_abs_min_value_guard_11495,
           sbyte_min_value_raises_overflow_exception_spec_6_1) {
    BEZEL_EXPECT_TRUE(printsExactly(
        absProbe("var x: sbyte := 0 - 127 - 1;"), "overflow"));
}
