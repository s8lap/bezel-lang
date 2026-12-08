// fix #10245 (spec §14.2 *Constraints* — "An unsatisfied constraint is a
// compile error at that site, naming the constraint, the ARGUMENT and the
// parameter it turns on", v0.361): a generic METHOD call's §14.2 constraint
// diagnostic names an INLINE ARRAY / FUNCTION TYPE / UNIT type argument as
// "the type argument" — the `class` and `value` bounds.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *A type parameter as the type
// argument*):
//   "An unsatisfied constraint is a compile error at that site, naming the
//    constraint, the argument and the parameter it turns on; nothing of it is
//    carried to the naming declaration's instantiations, which satisfy the
//    constraint by construction (§14.1)."
// and §14.2's bounds table (v0.361):
//   "where T: class" | "Non-nullable reference types only — classes ...
//    interfaces, `string`, function types."
//   "where T: value" | "Non-nullable value types — records, enums, choices
//    (§35), primitives, inline arrays (all forms), the unit type."
// — so an INLINE ARRAY fails the `class` bound, a FUNCTION TYPE fails the
// `value` bound, and the UNIT type fails the `class` bound.
//
// THE DEFECT. The call site's `argNameOf` lambda spells the offending type
// argument from its `declaration`, from a name-bearing `astNode`, or from the
// primitive keywords. An INLINE ARRAY (§15.1), a FUNCTION TYPE (§27.1) and
// the UNIT type (§4.7) carry NONE of those — the compiler knows their
// shapes intrinsically — so the lambda fell through to the literal string
// "the type argument", and the diagnostic read:
//
//   "type argument `the type argument` does not satisfy the constraint
//    `where T: class` (§14.2)"
//
// naming nothing. The three shapes are spelled with the SHARED speller
// (`spellTypeRefWithArgs`, sema/TypeSpelling.hpp): `[3]int`, `() -> int`,
// `unit`.
//
// ROWS (each RED on the base: the base's diagnostic names "the type
// argument" instead of the offending type):
//   Row 1 — the INLINE ARRAY at a `where T: class` bound.
//   Row 2 — the FUNCTION TYPE at a `where T: value` bound.
//   Row 3 — the UNIT type at a `where T: class` bound.
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's and
// #8591's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its TEXT — the text IS the defect here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The house §14.2 constraint diagnostic, spelled once.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: class` (\xC2\xA7" "14.2)";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the INLINE ARRAY `[3]int` at a `where T: class` bound (§15.1: an
// inline array is a VALUE type, so it satisfies `value`, not `class`).
// Before the fix: the diagnostic read "type argument `the type argument`".
//
// The diagnostic lands at the call (line 9, column 20).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_call_type_arg_spelling_10245,
           inline_array_type_argument_is_named_at_the_class_bound) {
    auto r = runAot(R"(module M;
public class Helpers
  public static method Cls<T>(): int where T: class
    return 1;
  end Cls;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Cls<[3]int>();
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `[3]int` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 2 — the FUNCTION TYPE `() -> int` at a `where T: value` bound
// (§27.1: a function type is a runtime-managed reference type, so it
// satisfies `class`, not `value`). Before the fix: the diagnostic read
// "type argument `the type argument`".
//
// The diagnostic lands at the call (line 9, column 20).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_call_type_arg_spelling_10245,
           function_type_argument_is_named_at_the_value_bound) {
    auto r = runAot(R"(module M;
public class Helpers
  public static method Val<T>(): int where T: value
    return 1;
  end Val;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Val<() -> int>();
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `() -> int` "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not satisfy the constraint `where T: value` (\xC2\xA7"
           "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 3 — the UNIT type `()` at a `where T: class` bound (§4.7: the unit
// type is a value type, so it satisfies `value`, not `class`). Before the
// fix: the diagnostic read "type argument `the type argument`".
//
// The diagnostic lands at the call (line 9, column 20).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_call_type_arg_spelling_10245,
           unit_type_argument_is_named_at_the_class_bound) {
    auto r = runAot(R"(module M;
public class Helpers
  public static method Cls<T>(): int where T: class
    return 1;
  end Cls;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Cls<()>();
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `unit` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
