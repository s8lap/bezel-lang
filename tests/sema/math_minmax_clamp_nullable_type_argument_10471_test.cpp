// fix #10471 -- sema: an EXPLICIT NULLABLE type argument at
// `Math.Min` / `Max` / `Clamp` over PRIMITIVE operands was ADMITTED.
//
// SPEC.
//
//   * stdlib §2.2 (v0.361):
//         public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Clamp<T>(value: T, low: T, high: T): T where
//             T: IComparable<T>;
//     -- ONE type parameter, ONE bound, and the result is T.
//   * spec §14.2 (v0.361) *Constraints*: "A type-bound constraint -- naming a
//     class or interface -- implies non-null T. A nullable type `MyClass?` or
//     `IFoo?` is distinct from its non-nullable form (§7.1) and a `null`
//     value satisfies no interface contract, so a class or interface bound
//     admits only non-nullable substitutions, as `where T: class` does". The
//     bound names the INTERFACE `IComparable<T>`, so only a NON-NULLABLE
//     substitution satisfies it.
//   * spec §14.5 (v0.361) *Constraints*: constraint satisfaction "is checked
//     after inference completes, on the full substitution, exactly as for a
//     written type-argument list"; and *Explicit lists are all-or-nothing*:
//     "When a full explicit list is supplied, no inference runs". The written
//     list IS the substitution.
//   * spec §14.1 (v0.361) *Instantiation and its site*: "a call to a generic
//     member at explicit or inferred type arguments" is an instantiation site,
//     so the written list is judged there.
//   * spec §7.1 (v0.361): `int?` is DISTINCT from `int`, and `string?` from
//     `string`.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ a3c7320be).
//
// The `Math.Min` / `Max` / `Clamp` arm of `typeCall`
// (`src/sema/ExprTypecheck_Calls.cpp`) asks §14.2's NULLABILITY question at
// the WRITTEN type argument in the CLASS / RECORD / ENUM / INTERFACE arm --
// but that arm is entered only when the OPERAND is of that family -- and in
// the time-value probe for a `DateTime?` / `TimeSpan?` head. The NUMERIC
// arm's own table (`stdlibNonComparableValueHead`, `src/sema/
// BuiltinValueTypes.hpp`, #8287 / #10442) answers the CONFORMING question
// only, and it skips a NULLABLE type on purpose (`if (!t || t->nullable)
// return {};`) because the nullability question was supposed to be asked
// elsewhere. Over a PRIMITIVE operand no arm asked it, so every one of the
// issue's repros COMPILED:
//
//     Math.Min<int?>(1, 2)              -- compiles
//     Math.Max<Object?>(1, 2)           -- compiles
//     Math.Clamp<string?>("b", "a", "c") -- compiles
//     Math.Max<double?>(1.5, 2.5)       -- compiles
//     Math.Clamp<char?>('a', 'b', 'c')  -- compiles
//     Math.Min<bool?>(true, false)      -- compiles
//
// The METHOD-REFERENCE formation of the very same list is already refused on
// exactly this ground (#6295 part 3: "a NULLABLE type argument never
// satisfies an interface constraint"), so the two spellings of ONE
// instantiation site disagreed.
//
// The fix asks the question in the NUMERIC arm as well, for the operands no
// other arm of that block answers it for, and reports it with the SAME
// diagnostic the class / record / enum / interface arm and the time-value
// probe use. Those arms keep their verdicts: a nullable `DateTime?` is still
// refused by the time-value probe, and a nullable `Animal?` by the
// class / record / enum / interface arm (whose own argument-conversion
// diagnostic comes first where the operand does not convert).
//
// ORACLE. `runAot` (the AOT path -- the strict oracle; the in-process JIT
// harness is deprecated). Every row asserts a COMPILE-TIME refusal at a REAL
// location and the SPECIFIC diagnostic, so a program that crashed, hung or
// was rejected for an unrelated reason cannot satisfy a row.
//
// There is no leak to loop over and no stdout to assert: every program here is
// REFUSED at compile time, so it never runs and never allocates -- the same
// shape as the neighbouring #10191 and #10442 rows. The admitting twins
// (`Math.Min<int>(1, 2)`, `Math.Max<double>(1.5, 2.5)`,
// `Math.Clamp<string>("b", "a", "c")`, `Math.Min(d, e)`, `Math.Min(a, b)`)
// are green on the base and live in the conformance corpus candidates, not
// here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {
bool rejectedWith(const bezel::test::JitResult& r, const std::string& needle) {
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

// The issue's repro, verbatim, with the call line parameterised so the three
// methods and the six failing type arguments are six rows over ONE program.
std::string primitiveProg(const std::string& line) {
    return "module P;\n"
           "public class Program\n"
           "  public static method Main(): int\n" +
           line +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// §14.2: "a class or interface bound admits only non-nullable substitutions".
const char* kNullableNotComparable =
    "does not satisfy the `where T: IComparable<T>` constraint";
}  // namespace

// The issue's first repro, verbatim: the base compiled it, ran it and
// printed `1`.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           min_nullable_int_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Min<int?>(1, 2).ToString());\n")),
        kNullableNotComparable));
}

// The issue's second repro, verbatim: the base compiled it, ran it and
// printed `2`.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           max_nullable_object_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Max<Object?>(1, 2).ToString());\n")),
        kNullableNotComparable));
}

// The issue's third repro, verbatim: the base compiled it, ran it and
// printed `b`.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           clamp_nullable_string_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Clamp<string?>(\"b\", \"a\", \"c\"));\n")),
        kNullableNotComparable));
}

// `Math.Max<double?>(1.5, 2.5)` -- the issue's fourth repro.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           max_nullable_double_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Max<double?>(1.5, 2.5).ToString());\n")),
        kNullableNotComparable));
}

// `Math.Clamp<char?>('a', 'b', 'c')` -- the issue's fifth repro.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           clamp_nullable_char_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Clamp<char?>('a', 'b', 'c'));\n")),
        kNullableNotComparable));
}

// `Math.Min<bool?>(true, false)` -- the issue's sixth repro. `bool` conforms
// to nothing anyway (#8287), so the row pins the NULLABLE ground and not the
// conforming one.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           min_nullable_bool_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Min<bool?>(true, false).ToString());\n")),
        kNullableNotComparable));
}

// `long` is the other numeric tower member the issue names: the same
// NUMERIC arm, the same bound.
BEZEL_TEST(sema_math_minmax_clamp_nullable_type_argument_10471,
           min_nullable_long_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Min<long?>(1, 2).ToString());\n")),
        kNullableNotComparable));
}
