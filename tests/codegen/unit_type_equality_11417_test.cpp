// Issue #11417 (§4.7, v0.377) -- the `=` / `<>` operator over the UNIT type.
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.377) --------------------
//
// spec §4.7 *The unit type*:
//   "`()` is the type with exactly one value, also written `()`. ... Any two
//   `()` values are equal: `() = ()` is `true` and `() <> ()` is `false`,
//   `Equals` is `true` at a `()` or boxed-`()` argument and `false` at any
//   other, `null` included, and `GetHashCode` is a fixed implementation-defined
//   constant"
//
// spec §8.4 *`=` and `<>`*:
//   "`a = b` invokes `a.Equals(b)`, with a null-safe wrapper: `null = null` is
//   `true`; `null = nonNull` and `nonNull = null` are `false`. `<>` is the
//   negation."
//
// --- THE DEFECT ------------------------------------------------------------
//
// MEASURED on the base (r49-batch49p at 73022ecbf), for a NON-NULLABLE unit
// operand:
//
//   if () = () then ... else ... end if;
//     -> printed the ELSE branch: the comparison answered FALSE.
//
//   var u: () := (); if u = () then ... else ... end if;
//     -> printed the ELSE branch: FALSE.
//
//   Console.WriteLine((u = ()).ToString());
//     -> compiled with the internal #3079 warning ("the argument of this
//        `Console.WriteLine` failed to lower to a value, so the whole
//        statement emits nothing") and printed NOTHING.
//
// THE CAUSE: the unit type has NO value representation -- a unit-typed
// expression lowers to `nullptr`, the backend's ONE representation of "this
// expression produced no lowered value" -- so `lowerBinary` had no operand to
// compare and bailed at its `if (!l || !r) return nullptr;`.  The enclosing
// statement was then degraded to a zero-initialised value (the #2434 / #3079
// notes), which is FALSE: `() = ()` answered FALSE.
//
// THE FIX: §4.7 gives the unit type exactly ONE value, so two non-nullable
// unit operands are ALWAYS that one value and the answer is a CONSTANT.  The
// NULLABLE unit `()?` carries §8.4's null-safe wrapper instead.
//
// --- THE ORACLE ------------------------------------------------------------
//
// `runAot` -- the strict AOT oracle (fork-isolated `Driver::compileFile` +
// clang link + native exec).  Every value row asserts the EXACT stdout: a
// silently wrong value (the #2434 / #3079 degraded-slot shape) exits 0, so
// "it ran" is not an oracle.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

using bezel::test::JitResult;
using bezel::test::runAot;

// The supporting declarations each row needs: a record with a unit-typed
// component, a method with a unit-typed parameter, a unit-typed method
// result, and a generic method whose type parameter is instantiated at the
// unit type.
std::string prog(const std::string& body) {
    return "module M; import System; "
           "public record URec(U: ()); "
           "public class Program "
           "public static method ParamEq(p: ()): bool => p = (); "
           "public static method MakeUnit(): () => (); "
           "public static method GenEq<T>(p: T): bool => p = (); "
           "public static method Main(): int " +
           body + " return 0; end Main; end Program;";
}

}  // namespace

// =====================================================================
// FIX ROW 1 -- §4.7: "`() = ()` is `true`".  The unit literal against
// the unit literal.
//
// Pre-fix: the comparison degraded to FALSE.
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_literal_against_unit_literal_is_equal) {
    auto r = runAot(prog(
        "Console.WriteLine((() = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 2 -- §4.7: the SAME rule over a LOCAL of the unit type.  The
// operand's VALUE is irrelevant (the type has exactly one value), so the
// answer is the constant TRUE.
//
// Pre-fix: the comparison degraded to FALSE.
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_local_against_unit_literal_is_equal) {
    auto r = runAot(prog(
        "var u: () := (); "
        "Console.WriteLine((u = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 3 -- §4.7: the SAME rule over a RECORD COMPONENT of the unit
// type (a record's own storage slot).
//
// Pre-fix: the comparison degraded to FALSE.
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_record_component_against_unit_literal_is_equal) {
    auto r = runAot(prog(
        "var r := new URec(()); "
        "Console.WriteLine((r.U = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 4 -- §4.7: the SAME rule over a PARAMETER of the unit type --
// the comparison inside the method's own body.
//
// Pre-fix: the return value degraded to FALSE (the #2491 note).
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_parameter_against_unit_literal_is_equal) {
    auto r = runAot(prog(
        "Console.WriteLine(ParamEq(()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 5 -- §4.7: the SAME rule over the RESULT of a CALL of the unit
// type -- and the call's SIDE EFFECT is kept (the operand is evaluated).
//
// Pre-fix: the comparison degraded to FALSE, and the call still ran.
// Post-fix: "True", and the call still runs.
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_call_result_against_unit_literal_is_equal) {
    auto r = runAot(prog(
        "Console.WriteLine((MakeUnit() = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 6 -- §4.7 + §8.4: the NULLABLE unit `()?` against the unit
// value.  `x = ()` is true iff `x` is NOT null (§8.4's wrapper: a null
// operand against a non-null one is false).
//
// Pre-fix: the comparison degraded to FALSE in BOTH cases (the `null` one
// wrong, the present one wrong).
// Post-fix: "False" for the null `()?`, "True" for the present one.
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           nullable_unit_against_the_unit_value_follows_the_null_safe_wrapper) {
    auto r = runAot(prog(
        "var x: ()? := null; "
        "Console.WriteLine((x = ()).ToString()); "
        "var y: ()? := (); "
        "Console.WriteLine((y = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nTrue\n"));
}

// =====================================================================
// FIX ROW 7 -- §8.4: the unit value against `null`.  `null = nonNull` and
// `nonNull = null` are false, and `()` is never null.
//
// Pre-fix: the comparison degraded to FALSE in both directions -- the
// `null = ()` direction was right, the `() = null` one was right by
// accident, and the statement emitted NOTHING for both.
// Post-fix: "False" and "False", each on its own line.
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_value_against_null_is_false) {
    auto r = runAot(prog(
        "Console.WriteLine((() = null).ToString()); "
        "Console.WriteLine((null = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nFalse\n"));
}

// =====================================================================
// FIX ROW 8 -- §4.7 + §14.1: a GENERIC type parameter instantiated at the
// unit type.  The body's `p = ()` is read at the instantiation (§14.1), so
// the answer is the constant TRUE.
//
// Pre-fix: the comparison degraded to FALSE.
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           generic_type_parameter_at_the_unit_type_is_equal) {
    auto r = runAot(prog(
        "var u: () := (); "
        "Console.WriteLine(GenEq(u).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 9 -- §4.7 + §15.1: the unit type as an INLINE ARRAY's element
// type -- the element read against the unit literal.
//
// Pre-fix: the comparison degraded to FALSE.
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_unit_type_equality_11417,
           unit_inline_array_element_against_unit_literal_is_equal) {
    auto r = runAot(prog(
        "var arr: [3]() := [(), (), ()]; "
        "Console.WriteLine((arr[0] = ()).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}
