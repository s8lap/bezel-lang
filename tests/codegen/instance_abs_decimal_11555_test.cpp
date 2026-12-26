// Regression tests for #11555 — the INSTANCE spelling of `Abs` on a
// `decimal` emitted MALFORMED IR: the integer comparison and the integer
// subtraction were emitted for the `decimal` STRUCT, so the compiler aborted
// with "IR verification failed".
//
// ─── THE NORMATIVE SENTENCES (read at v0.377) ─────────────────────────────
//
// spec §4.4 "decimal" (docs/Bezel_Language_Spec.md):
//   "High-precision decimal floating-point. 28–29 significant decimal digits.
//    Exact representation of finite decimal fractions: the values are exactly
//    ±m × 10^−s for integers 0 ≤ m ≤ 2^96 − 1 and 0 ≤ s ≤ 28 (`MaxValue`,
//    stdlib §9.3, is 2^96 − 1); neither the scale s nor the sign of a zero is
//    part of the value."
//
// The range is SYMMETRIC about zero, so the absolute value of a `decimal` is
// representable: it is the magnitude of the value, and nothing is raised.
//
// spec §6.4 "Decimal arithmetic" (v0.377):
//   "`decimal` arithmetic raises `OverflowException` on overflow and
//    `DivideByZeroException` on division by zero ... There is no `Infinity` or
//    `NaN` for `decimal`."
//
// stdlib §9.3 "Decimal" (v0.377): "`MinValue` is `-79228162514264337593543950335`
//    and `MaxValue` is `79228162514264337593543950335`" — the range's two ends
//    are each other's magnitudes.
//
// stdlib §2.2 "Math": "`Abs(x: decimal): decimal`" — the STATIC spelling of
// the same operation, whose verdict the instance spelling must AGREE with.
//
// ─── WHAT THE DEFECT WAS ───────────────────────────────────────────────────
//
// The instance `Abs` lowering (`src/codegen/LlvmBackend_Exprs.cpp`,
// `Emitter::lowerExprInner`) had TWO arms: a floating-point one (`llvm.fabs`)
// and an INTEGER one — `CreateICmpSLT` against zero and a `CreateNeg`. A
// `decimal` is a STRUCT (§4.4), not an integer, so that arm emitted
//
//   %8 = icmp slt %bz.decimal %7, i1 false
//   Both operands to ICmp instruction are not of the same type!
//   Integer arithmetic operators only work with integral types!
//   bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// — the COMPILER ABORTED, so no program over a `decimal` receiver compiled at
// all. The STATIC spelling (`Math.Abs(decimal)`, `src/codegen/LlvmBackend_Calls.cpp`)
// already used the runtime's own decimal path (`bz_decimal_cmp` against zero,
// `bz_decimal_neg` for the negation) and was correct.
//
// ─── THE FIX ───────────────────────────────────────────────────────────────
//
// The absolute value of a `decimal` is now the runtime's, in ONE place
// (`src/codegen/AbsDecimal.hpp`, `absDecimalValue`), used by BOTH spellings:
// the instance one here and the static one in `LlvmBackend_Calls.cpp`. The two
// spellings of one operation cannot drift apart again.
//
// ─── WHAT THE ROWS PIN ────────────────────────────────────────────────────
//
// Every row below is RED on the base (the compiler aborted with "IR
// verification failed", so the program never ran) and GREEN with the fix (the
// program prints the decimal). The rows cover the decimal's shapes: a local,
// a class FIELD, a PROPERTY, a CALL RESULT, an interpolation hole beside a
// `string`, a generic call's type-argument substitution, a loop of 200, the
// range's negative end, and the agreement with the STATIC spelling.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;
using bezel::test::runAotOut;

namespace {

// The program text: `decls` are the declarations beside `Program` (a holder
// class), `members` the extra members INSIDE `Program` (a helper method),
// `body` the statements of `Main`.
std::string prog(const std::string& decls, const std::string& members,
                 const std::string& body) {
    return "module M; import System; " + decls +
           "public class Program " + members +
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The program must COMPILE, RUN, and print exactly `expected`. The
// "IR verification failed" assertion is the point of the issue: the base
// aborted the compiler there, so the row must name that diagnostic and not
// merely the absence of a crash.
void expectPrinted(const std::string& decls, const std::string& members,
                   const std::string& body, const std::string& expected) {
    auto r = runAot(prog(decls, members, body));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(runAotOut(prog(decls, members, body)), expected);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE — the instance `Abs` of a `decimal`.
// ===========================================================================

// `decimal -2.5m` — the issue's repro.  The base aborted the compiler with
// "IR verification failed"; the absolute value is 2.5.
BEZEL_TEST(instance_abs_decimal_11555,
           negative_decimal_absolute_value_is_the_magnitude_6_4) {
    expectPrinted("", "", "    var x: decimal := -2.5m; Console.WriteLine($\"{x.Abs()}\");",
                  "2.5");
}

// A POSITIVE `decimal` is its own absolute value.
BEZEL_TEST(instance_abs_decimal_11555,
           positive_decimal_absolute_value_is_the_decimal_6_4) {
    expectPrinted("", "", "    var x: decimal := 2.5m; Console.WriteLine($\"{x.Abs()}\");",
                  "2.5");
}

// ZERO is its own absolute value — and `decimal` has no signed zero (§4.4:
// "neither the scale s nor the sign of a zero is part of the value").
BEZEL_TEST(instance_abs_decimal_11555, zero_decimal_absolute_value_is_zero_6_4) {
    expectPrinted("", "", "    var x: decimal := 0m; Console.WriteLine($\"{x.Abs()}\");",
                  "0");
}

// ===========================================================================
// THE MATRIX — the receiver POSITIONS the instance spelling reaches.
// ===========================================================================

// The operand in a CLASS FIELD.
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_field_absolute_value_is_the_magnitude_6_4) {
    expectPrinted(
        "public class Holder public D: decimal := -2.5m; end Holder; ", "",
        "    var h := new Holder(); Console.WriteLine($\"{h.D.Abs()}\");",
        "2.5");
}

// The operand in a PROPERTY.
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_property_absolute_value_is_the_magnitude_6_4) {
    expectPrinted(
        "public class Holder public property E: decimal := -2.5m; end Holder; ", "",
        "    var h := new Holder(); Console.WriteLine($\"{h.E.Abs()}\");",
        "2.5");
}

// The operand in a CALL RESULT.
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_call_result_absolute_value_is_the_magnitude_6_4) {
    expectPrinted(
        "", "  private static method Make(): decimal => -2.5m; ",
        "    Console.WriteLine($\"{Make().Abs()}\");",
        "2.5");
}

// The operand in an INTERPOLATION HOLE beside a `string`: the hole's
// rendered text is the observable, and the `string` makes this row a
// `string`-carrying program (run under ASan).
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_interpolation_hole_keeps_the_magnitude_6_4) {
    expectPrinted(
        "",
        "",
        "    var x: decimal := -2.5m; var s := \"v=\"; "
        "    Console.WriteLine($\"{s}{x.Abs()}\");",
        "v=2.5");
}

// The operand carried through a GENERIC method's type argument.
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_generic_substitution_keeps_the_magnitude_6_4) {
    expectPrinted(
        "", "  private static method F<T>(x: T): T => x; ",
        "    var x: decimal := -2.5m; Console.WriteLine($\"{F(x).Abs()}\");",
        "2.5");
}

// The operand in a loop of 200.
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_absolute_value_in_a_loop_of_200_6_4) {
    expectPrinted(
        "",
        "",
        "    var total: decimal := 0m; "
        "    for var i in 0..<200 do var x: decimal := decimal(0 - i); "
        "      total := total + x.Abs(); "
        "    end; "
        "    Console.WriteLine($\"{total}\");",
        "19900");
}

// The range's NEGATIVE END: §4.4's range is symmetric about zero, so the
// absolute value of `MinValue` is `MaxValue` and NOTHING is raised.
BEZEL_TEST(instance_abs_decimal_11555,
           decimal_min_value_absolute_value_is_max_value_4_4) {
    expectPrinted(
        "",
        "",
        "    var x: decimal := decimal.MinValue; Console.WriteLine($\"{x.Abs()}\");",
        "79228162514264337593543950335");
}

// The instance spelling AGREES with the STATIC one (stdlib §2.2
// `Abs(x: decimal): decimal`): both are 2.5 at the same value.
BEZEL_TEST(instance_abs_decimal_11555,
           instance_and_static_spellings_agree_2_2) {
    expectPrinted(
        "",
        "",
        "    var x: decimal := -2.5m; "
        "    Console.WriteLine($\"{x.Abs()}\"); "
        "    Console.WriteLine($\"{Math.Abs(x)}\");",
        "2.5\n2.5");
}
