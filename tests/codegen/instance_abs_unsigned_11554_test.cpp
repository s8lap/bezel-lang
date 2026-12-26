// Regression tests for #11554 — the INSTANCE spelling of `Abs` on an
// UNSIGNED numeric primitive negated the operand's BIT PATTERN: `byte 200`
// printed 56, `uint 4000000000` printed 294967296.
//
// ─── THE NORMATIVE SENTENCES (read at v0.377) ─────────────────────────────
//
// spec §6.1 "Integer arithmetic" (docs/Bezel_Language_Spec.md):
//   "Operators `+`, `-`, `*`, `/`, `mod`, unary `-`, `++`, and `--` on integer
//    types are checked for overflow. An operation whose mathematical result
//    is not representable in the result type raises `OverflowException`."
//
// The absolute value of a NON-NEGATIVE integer is that integer, and the
// integer IS representable in its own type — so §6.1's checked-arithmetic
// rule raises NOTHING at an unsigned operand, and the result is the operand.
//
// spec §4.2 "Integer types" (v0.377) gives the UNSIGNED types' ranges:
// `byte` 0..255, `ushort` 0..65535, `uint` 0..4294967295, `ulong`
// 0..2^64-1 — every value of each is non-negative.
//
// ─── WHAT THE DEFECT WAS ───────────────────────────────────────────────────
//
// The instance `Abs` lowering (`src/codegen/LlvmBackend_Exprs.cpp`,
// `Emitter::lowerExprInner`) had TWO arms: a floating-point one (`llvm.fabs`)
// and an integer one that compared the receiver SIGNEDLY
// (`CreateICmpSLT`) and selected the NEGATION of the receiver.  For an
// UNSIGNED operand that comparison reads the operand's bit pattern as a
// signed number, so `byte 200` (0xC8) was read as -56 and the arm answered
// 56; `uint 4000000000` (0xEE6B2800) was read as -294967296 and answered
// 294967296; `byte 255` was read as -1 and answered 1.
//
// The house predicate for an unsigned primitive is `isUnsignedPrim`
// (`src/codegen/LlvmBackend_Layout.cpp`): `byte`/`ushort`/`uint`/`ulong`/
// `char`.  The fix asks it at the `Abs` arm, so the two spellings of the
// signedness question cannot drift apart.
//
// ─── WHAT THE ROWS PIN ────────────────────────────────────────────────────
//
// Every row below is RED on the base (the program printed the negated bit
// pattern) and GREEN with the fix (the program prints the operand).  The
// rows cover the four UNSIGNED integer types of §4.2 and the receiver
// POSITIONS the instance spelling reaches: a local, a class FIELD, a
// PROPERTY, a CALL RESULT, an interpolation hole, a generic call's
// type-argument substitution, and a loop.
//
// The admitting twins — the SIGNED spelling (`int -5` → 5), the `char`
// spelling, and the STATIC `Math.Abs` — are GREEN on the base and pin
// nothing about this fix, so they are in the lane's `corpus-candidates/`
// directory, not gtest rows (lane contract §7).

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

// The program must COMPILE, RUN, and print exactly `expected`.
void expectPrinted(const std::string& decls, const std::string& members,
                   const std::string& body, const std::string& expected) {
    auto r = runAot(prog(decls, members, body));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_EQ(runAotOut(prog(decls, members, body)), expected);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE — an UNSIGNED operand's absolute value is the
// operand.  §6.1: the result is representable, so nothing is raised.
// ===========================================================================

// `byte 200` — 0xC8, which the signed comparison read as -56.  The base
// printed 56.
BEZEL_TEST(instance_abs_unsigned_11554,
           byte_absolute_value_is_the_operand_6_1) {
    expectPrinted("", "", "    var a: byte := 200; Console.WriteLine($\"{a.Abs()}\");",
                  "200");
}

// `byte 255` — 0xFF, read as -1 by the signed comparison; the base printed
// 1.
BEZEL_TEST(instance_abs_unsigned_11554,
           byte_max_absolute_value_is_the_operand_6_1) {
    expectPrinted("", "", "    var a: byte := 255; Console.WriteLine($\"{a.Abs()}\");",
                  "255");
}

// `ushort 65535` — 0xFFFF, read as -1; the base printed 1.
BEZEL_TEST(instance_abs_unsigned_11554,
           ushort_max_absolute_value_is_the_operand_6_1) {
    expectPrinted("", "", "    var a: ushort := 65535; Console.WriteLine($\"{a.Abs()}\");",
                  "65535");
}

// `uint 4000000000` — 0xEE6B2800, read as -294967296; the base printed
// 294967296.
BEZEL_TEST(instance_abs_unsigned_11554,
           uint_absolute_value_is_the_operand_6_1) {
    expectPrinted("", "", "    var a: uint := 4000000000; Console.WriteLine($\"{a.Abs()}\");",
                  "4000000000");
}

// `ulong 18446744073709551615` — the whole 64-bit range, read as -1; the
// base printed 1.
BEZEL_TEST(instance_abs_unsigned_11554,
           ulong_max_absolute_value_is_the_operand_6_1) {
    expectPrinted(
        "",
        "",
        "    var a: ulong := 18446744073709551615; Console.WriteLine($\"{a.Abs()}\");",
        "18446744073709551615");
}

// ===========================================================================
// THE MATRIX — the receiver POSITIONS the instance spelling reaches.
//
// The instance `Abs` reads its receiver through `lowerExpr(*ma->target)`,
// so every position the receiver can hold is a position the arm must read
// the operand's SIGNEDNESS at.
// ===========================================================================

// The operand in a CLASS FIELD (the field's own storage is the operand).
// The base printed 56.
BEZEL_TEST(instance_abs_unsigned_11554,
           unsigned_field_absolute_value_is_the_operand_6_1) {
    expectPrinted(
        "public class Holder public A: byte := 200; end Holder; ", "",
        "    var h := new Holder(); Console.WriteLine($\"{h.A.Abs()}\");",
        "200");
}

// The operand in a PROPERTY (the getter's result is the operand).
BEZEL_TEST(instance_abs_unsigned_11554,
           unsigned_property_absolute_value_is_the_operand_6_1) {
    expectPrinted(
        "public class Holder public property B: byte := 200; end Holder; ", "",
        "    var h := new Holder(); Console.WriteLine($\"{h.B.Abs()}\");",
        "200");
}

// The operand in a CALL RESULT (the callee's result is the operand).
BEZEL_TEST(instance_abs_unsigned_11554,
           unsigned_call_result_absolute_value_is_the_operand_6_1) {
    expectPrinted(
        "", "  private static method Make(): byte => 200; ",
        "    Console.WriteLine($\"{Make().Abs()}\");",
        "200");
}

// The operand in an INTERPOLATION HOLE that also carries a `string`: the
// hole's rendered text is the observable, and the `string` is what makes
// this row a `string`-carrying program (run under ASan).
BEZEL_TEST(instance_abs_unsigned_11554,
           unsigned_interpolation_hole_keeps_the_operand_6_1) {
    expectPrinted(
        "",
        "",
        "    var a: byte := 200; var s := \"v=\"; "
        "    Console.WriteLine($\"{s}{a.Abs()}\");",
        "v=200");
}

// The operand carried through a GENERIC method's type argument: the call
// substitutes `byte` for `T`, and the substitution must not change the
// operand's sign.
BEZEL_TEST(instance_abs_unsigned_11554,
           unsigned_generic_substitution_keeps_the_operand_6_1) {
    expectPrinted(
        "", "  private static method F<T>(x: T): T => x; ",
        "    var a: byte := 200; Console.WriteLine($\"{F(a).Abs()}\");",
        "200");
}

// The operand in a loop of 200: the arm is emitted once, so a value that
// changes across the iterations would show it.  The base printed 11200
// (200 x 56).
BEZEL_TEST(instance_abs_unsigned_11554,
           unsigned_absolute_value_in_a_loop_of_200_6_1) {
    expectPrinted(
        "",
        "",
        "    var total: int := 0; "
        "    for var i in 0..<200 do var a: byte := byte(i); "
        "      total := total + int(a.Abs()); "
        "    end; "
        "    Console.WriteLine($\"{total}\");",
        "19900");
}

// §7.4: a narrowed `T?` is read as a `T`. The receiver kept its null flag, so
// the compiler stopped with malformed IR for every number type.
BEZEL_TEST(instance_abs_unsigned_11554, narrowed_receiver_is_unwrapped_7_4) {
    expectPrinted(
        "", "",
        "    var u: ulong? := 18446744073709551615UL; var i: int? := -5; "
        "    var d: double? := -1.5; "
        "    if u is not null and i is not null and d is not null then "
        "      Console.WriteLine($\"{u.Abs()} {i.Abs()} {d.Abs()}\"); "
        "    end if;",
        "18446744073709551615 5 1.5");
}
