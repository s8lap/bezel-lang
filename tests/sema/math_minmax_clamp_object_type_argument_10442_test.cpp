// fix #10442 -- sema: `Math.Min<Object>` / `Max<Object>` / `Clamp<Object>` and
// an INFERRED `Object` type argument reached the NUMERIC arm's own table
// (`stdlibNonComparableValueHead`), whose head list knew `bool` / `Boolean` /
// `IntPtr` / `UIntPtr` -- but NOT `Object` -- so `Object` was ADMITTED.
//
// SPEC.
//
//   * stdlib §2.2 (v0.361):
//         public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Clamp<T>(value: T, low: T, high: T): T where
//             T: IComparable<T>;
//     -- ONE type parameter, ONE bound, and the result is T.
//   * spec §14.2 (v0.361) *Interface conformance*: "For an interface I and a
//     candidate type T, T conforms to I exactly when one of the following
//     holds:" and then
//       rule 1: "T is a class that lists I (or any interface extending I) in
//                its inheritance clause ..." -- `Object` is the ROOT CLASS
//                (§8.1: `public class Object` with NO inheritance clause and
//                NO `CompareTo`), so it LISTS NOTHING;
//       rule 5: "T is a primitive. A primitive conforms to the interfaces its
//                standard-library declaration lists ... and stdlib §9 declares
//                that type in record syntax" -- `Object` is modelled as a
//                PRIMITIVE lookup key (`PrimitiveType::Object`), and stdlib §9
//                declares NO `Object` record at all, so its declaration lists
//                NO interface.
//     So `Object` conforms to NOTHING -- in particular not to
//     `IComparable<Object>`, and `where T: IComparable<T>` with T = `Object`
//     is unsatisfied.
//   * stdlib §2.8 (v0.361) records the same from the other side: "the stdlib's
//     primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at
//     their own type only (`Int32: IComparable<int>`, `String:
//     IComparable<string>`, ...); both interfaces are invariant ..., so no
//     `IComparable<Object>`/`IEquatable<Object>` view of them exists".
//   * spec §8.1 (v0.361): `Object` is the root class; "User code cannot
//     redeclare or replace `Object`" -- and `System.Object` is its qualified
//     name (§2.7 rule 2), so it names the SAME type.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 04126a42c).
//
// The NUMERIC arm's own table `stdlibNonComparableValueHead`
// (`src/sema/BuiltinValueTypes.hpp`) is the gate that refuses the built-in
// value types that declare NO `IComparable<T>` (#8287: `Boolean` lists
// `IEquatable<bool>` only, stdlib §9.4; `IntPtr` / `UIntPtr` list no base at
// all, stdlib §10.0). It is called from exactly two sites --
// `src/sema/ExprTypecheck_Calls.cpp:27405` (the EXPLICIT type argument) and
// `:27410` (the INFERRED operand type) -- and both sit inside the numeric
// arm's `if (mathNarrowedOk)` block.
//
// `Object` was MISSING from that head list, so BOTH shapes the issue lists
// were admitted:
//
//   * `Math.Min<Object>(1, 2)` -- COMPILED, RAN, printed `1`: the explicit
//     type argument was judged by the numeric path and the call went through
//     the numeric comparison.
//   * `Math.Min(x: Object, y: Object)` (T INFERRED) -- COMPILED, RAN, and
//     printed NOTHING, with the warning "internal: the argument of this
//     `Console.WriteLine` failed to lower to a value ... (#3079)".
//
// Both are refused after the fix, with the §14.2 constraint diagnostic naming
// the offending type argument -- exactly the verdict `bool` already gets.
//
// SCOPE. The CLASS / RECORD / ENUM / INTERFACE arm is a DIFFERENT arm
// (#10191, `f78667693`): it judges the bound at the OPERAND's type and
// already refuses `Object`. This file is about the NUMERIC arm's own table.
//
// ORACLE. `runAot` (the AOT path -- the strict oracle; the in-process JIT
// harness is deprecated). Every row asserts a COMPILE-TIME refusal at a REAL
// location and the SPECIFIC diagnostic, so a program that crashed, hung or
// was rejected for an unrelated reason cannot satisfy a row.
//
// There is no leak to loop over and no stdout to assert: every program here is
// REFUSED at compile time, so it never runs and never allocates -- the same
// shape as the neighbouring #10191 rows. The admitting twins
// (`Math.Min<int>(1, 2)`, `Math.Min<Animal>(d, e)`, `Math.Min(d, e)`) are
// green on the base and live in the conformance corpus candidates, not here.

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

// The EXPLICIT type argument over PRIMITIVE operands -- the issue's first
// repro, verbatim. The call line is parameterised so the three methods are
// three rows over ONE program.
std::string primitiveProg(const std::string& line) {
    return "module P;\n"
           "public class Program\n"
           "  public static method Main(): int\n" +
           line +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The INFERRED type argument -- the issue's second repro, verbatim: the
// operands are declared `Object`, so T is INFERRED as `Object` (§14.5) and
// the table is asked about the OPERAND's type (`:27410`).
std::string objectOperandProg(const std::string& line) {
    return "module P;\n"
           "public class Animal: IComparable<Animal>\n"
           "  public K: int;\n"
           "  public constructor(k: int) this.K := k; end constructor;\n"
           "  public method CompareTo(other: Animal): int => this.K - other.K;\n"
           "end Animal;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    using var a := new Animal(3);\n"
           "    using var b := new Animal(1);\n"
           "    var x: Object := a;\n"
           "    var y: Object := b;\n" +
           line +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// §14.2: `Object` conforms to nothing, so `where T: IComparable<T>` is
// unsatisfied at T = `Object` -- the same verdict `bool` gets.
const char* kObjectNotComparable =
    "type argument `Object` does not satisfy the constraint `where T: "
    "IComparable<T>`";
}  // namespace

// The issue's first repro, verbatim: the base compiled it, ran it, and
// printed `1`.
BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           min_object_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Min<Object>(1, 2).ToString());\n")),
        kObjectNotComparable));
}

// `Max<Object>` alone (a fix that retyped only `Min` leaves it admitted).
BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           max_object_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Max<Object>(1, 2).ToString());\n")),
        kObjectNotComparable));
}

// `Clamp<Object>` (three operands; the same arm judges the bound).
BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           clamp_object_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Clamp<Object>(1, 2, 3).ToString());\n")),
        kObjectNotComparable));
}

// The issue's second repro, verbatim: the base compiled it, ran it, and
// printed NOTHING (the #3079 "failed to lower to a value" warning). T is
// INFERRED here, so the table is asked about the OPERAND's type.
BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           min_inferred_object_operands_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(objectOperandProg(
            "    Console.WriteLine(Math.Min(x, y).ToString());\n")),
        kObjectNotComparable));
}

BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           max_inferred_object_operands_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(objectOperandProg(
            "    Console.WriteLine(Math.Max(x, y).ToString());\n")),
        kObjectNotComparable));
}

BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           clamp_inferred_object_operands_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(objectOperandProg(
            "    Console.WriteLine(Math.Clamp(x, y, x).ToString());\n")),
        kObjectNotComparable));
}

// `System.Object` -- §8.1: "its module is `System` ..., so `System.Object` is
// its qualified name" -- names the SAME root type, so it is the SAME verdict
// (the base compiled and ran it too).
BEZEL_TEST(sema_math_minmax_clamp_object_type_argument_10442,
           min_system_object_type_argument_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(primitiveProg(
            "    Console.WriteLine(Math.Min<System.Object>(1, 2).ToString());\n")),
        kObjectNotComparable));
}
