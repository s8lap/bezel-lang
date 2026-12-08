// fix #10191 -- sema: `Math.Min<T>` / `Max<T>` / `Clamp<T>` with an EXPLICIT
// type-argument list judged the bound `where T: IComparable<T>` at the
// OPERAND's type, so an unsound instantiation was admitted.
//
// SPEC.
//
//   * stdlib §2.2 (v0.361):
//         public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Clamp<T>(value: T, low: T, high: T): T where
//             T: IComparable<T>;
//     — ONE type parameter, ONE bound, and the result is T.
//   * spec §14.5 (v0.361) *Explicit lists are all-or-nothing*: "When a full
//     explicit list is supplied, no inference runs", and *Constraints*:
//     "constraint satisfaction is checked after inference completes, on the
//     full substitution, exactly as for a written type-argument list."
//   * spec §14.2 (v0.361) *Interface conformance* rule 1 (a class LISTS the
//     interface in its inheritance clause) and rule 5 (a primitive conforms to
//     the interfaces its standard-library declaration lists): `Object` is the
//     ROOT CLASS (§8.1) — it lists no interface and declares no `CompareTo` —
//     so it does NOT conform to `IComparable<Object>`; stdlib §2.8 records the
//     same ("no `IComparable<Object>`/`IEquatable<Object>` view of them
//     exists"). And §14.2: "A type-bound constraint — naming a class or
//     interface — implies non-null T", so a NULLABLE `T` satisfies nothing.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ bd1506a31).
//
// The class / record / enum / interface arm read the written type argument
// only when it was a NON-NULLABLE Named type with a declaration, and fell
// back to the OPERAND's type otherwise. So:
//
//   * `Math.Min<Object>(d, o)` — `Object` is a PRIMITIVE type argument
//     (`PrimitiveType::Object`) — was judged at the operand `Animal`, which
//     conforms; the call was typed `Animal`, and codegen called
//     `Animal.CompareTo(other: Animal)` with an `Other` operand: the issue's
//     repro COMPILED and PRINTED `-7` (`Other.Z` read as `Animal.K` — a type
//     confusion).
//   * `Math.Min<Animal?>(d, e)` — a NULLABLE type argument — was judged at
//     the operand too, and was admitted.
//
// Both are refused after the fix.
//
// ORACLE. `runAot` (the AOT path — the strict oracle; the in-process JIT
// harness is deprecated). Every row asserts a COMPILE-TIME refusal at a REAL
// location and the SPECIFIC diagnostic, so a program that crashed, hung or
// was rejected for an unrelated reason cannot satisfy a row.
//
// There is no leak to loop over and no stdout to assert: the program is
// REFUSED at compile time, so it never runs and never allocates. The
// admitting twins (`Math.Min<Animal>(d, e)`, `Math.Min<int>(1, 2)`,
// `Math.Min(d, e)`) are green on the base and live in the conformance corpus
// candidates, not here.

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
// methods and the two failing type arguments are six rows over ONE program.
std::string animalOtherProg(const std::string& line) {
    return "module P;\n"
           "public class Other: IComparable<Other>\n"
           "  public Z: int;\n"
           "  public constructor(k: int) this.Z := k; end constructor;\n"
           "  public method CompareTo(other: Other): int => this.Z - other.Z;\n"
           "end Other;\n"
           "public class Animal: IComparable<Animal>\n"
           "  public K: int;\n"
           "  public constructor(k: int) this.K := k; end constructor;\n"
           "  public method CompareTo(other: Animal): int => this.K - other.K;\n"
           "end Animal;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    using var d := new Animal(3);\n"
           "    using var e := new Animal(1);\n"
           "    using var o := new Other(-7);\n" +
           line +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// §14.2: `Object` conforms to nothing.
const char* kObjectNotComparable =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IComparable<T>`";
// §14.2: "A type-bound constraint — naming a class or interface — implies
// non-null T."
const char* kNullableNotComparable =
    "nullable type `Animal?` does not satisfy the `where T: IComparable<T>` "
    "constraint";
}  // namespace

// The issue's repro, verbatim: the base compiled it and printed `-7`.
// `Other.Z` was read as `Animal.K` — a type confusion.
BEZEL_TEST(sema_math_minmax_clamp_explicit_type_argument_bound_10191,
           min_object_type_argument_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Min<Object>(d, o).K.ToString());\n")),
        kObjectNotComparable));
}

// `Max<Object>` alone (a fix that retyped only `Min` leaves it admitted).
BEZEL_TEST(sema_math_minmax_clamp_explicit_type_argument_bound_10191,
           max_object_type_argument_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Max<Object>(d, o).K.ToString());\n")),
        kObjectNotComparable));
}

// `Clamp<Object>` (three operands; the same arm judges the bound).
BEZEL_TEST(sema_math_minmax_clamp_explicit_type_argument_bound_10191,
           clamp_object_type_argument_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Clamp<Object>(d, e, o).K.ToString());\n")),
        kObjectNotComparable));
}

// A NULLABLE type argument: §14.2 implies non-null T.
BEZEL_TEST(sema_math_minmax_clamp_explicit_type_argument_bound_10191,
           min_nullable_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Min<Animal?>(d, e).K.ToString());\n")),
        kNullableNotComparable));
}

BEZEL_TEST(sema_math_minmax_clamp_explicit_type_argument_bound_10191,
           max_nullable_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Max<Animal?>(d, e).K.ToString());\n")),
        kNullableNotComparable));
}

// `Clamp<Animal?>` over three `Animal`s — every operand converts to the
// written `Animal?` (§5.1's nullable lifting), so the call reaches the BOUND
// check rather than the argument-conversion check of #10171.
BEZEL_TEST(sema_math_minmax_clamp_explicit_type_argument_bound_10191,
           clamp_nullable_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Clamp<Animal?>(d, e, d).ToString());\n")),
        kNullableNotComparable));
}
