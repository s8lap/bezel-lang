// fix #10171 -- sema: `Math.Min<T>` / `Max<T>` / `Clamp<T>` with an EXPLICIT
// type-argument list typed the call as the OPERAND's type, not T, so a member
// only the operand's class declares was admitted on the result.
//
// SPEC. stdlib §2.2 (v0.361): `public static method Min<T>(a: T, b: T): T
// where T: IComparable<T>` (`Max`, `Clamp` beside it) -- the result is T.
// Spec §14.5 (v0.361): an explicit type-argument list binds T. So
// `Math.Min<IFoo>(c0, c1)` over two `Node` operands is an `IFoo`, and §11.2
// says a value of interface type exposes only the interface's own members:
// `.V` (a field of `Node`) is a compile error. Likewise `Math.Max<Animal>(d,
// e)` over two `Dog` operands is an `Animal`, which has no `Tag` (§11.3).
//
// The admitting twins (`.Key()` on `IFoo`, `.K` on `Animal`) are green on the
// base and live in the conformance corpus candidates, not here.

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

const char* kIfaceNeedle = "no member `V` on interface `IFoo`";

std::string nodeProg(const std::string& line) {
    return "module P;\n"
           "interface IFoo: IComparable<IFoo>\n"
           "  method Key(): int;\n"
           "end IFoo;\n"
           "class Node: IFoo\n"
           "  public V: int;\n"
           "  public constructor(v: int) this.V := v; end constructor;\n"
           "  public method Key(): int => this.V;\n"
           "  public method CompareTo(other: int): int => 0;\n"
           "  public method CompareTo(other: IFoo?): int => other!.Key() - this.V;\n"
           "end Node;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    using var c0 := new Node(0);\n"
           "    using var c1 := new Node(2);\n"
           "    using var c2 := new Node(1);\n" +
           line +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}
}  // namespace

// The issue's repro, verbatim (the base admitted it and printed "2 0").
BEZEL_TEST(sema_math_min_explicit_result_type_10171, min_iface_result_member_of_operand_class_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(nodeProg("    Console.WriteLine(Math.Min<IFoo>(c0, c1).V.ToString() + \" \" + "
                        "Math.Max<IFoo>(c0, c1).Key().ToString());\n")),
        kIfaceNeedle));
}

// `Max<IFoo>` alone (a fix that retyped only `Min` leaves it admitted).
BEZEL_TEST(sema_math_min_explicit_result_type_10171, max_iface_result_member_of_operand_class_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(nodeProg("    Console.WriteLine(Math.Max<IFoo>(c0, c1).V.ToString());\n")),
        kIfaceNeedle));
}

// `Clamp<IFoo>` (three operands; the same arm types the result).
BEZEL_TEST(sema_math_min_explicit_result_type_10171, clamp_iface_result_member_of_operand_class_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(nodeProg("    Console.WriteLine(Math.Clamp<IFoo>(c2, c1, c0).V.ToString());\n")),
        kIfaceNeedle));
}

// A BASE-CLASS T: `Max<Animal>(d, e)` over two `Dog`s is an `Animal`, and
// `Tag` is declared on `Dog` only (§11.3). The base admitted it and printed 9.
// A fix that retyped only an INTERFACE T leaves this admitted.
BEZEL_TEST(sema_math_min_explicit_result_type_10171, max_base_class_result_member_of_derived_operand_rejected_stdlib_2_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot("module P;\n"
               "public class Animal: IComparable<Animal>\n"
               "  public K: int;\n"
               "  public constructor(k: int) this.K := k; end constructor;\n"
               "  public method CompareTo(other: Animal): int => this.K - other.K;\n"
               "end Animal;\n"
               "public class Dog: Animal\n"
               "  public Tag: int;\n"
               "  public constructor(k: int) base(k); this.Tag := 9; end constructor;\n"
               "end Dog;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    using var d := new Dog(3);\n"
               "    using var e := new Dog(1);\n"
               "    Console.WriteLine(Math.Max<Animal>(d, e).Tag.ToString());\n"
               "    return 0;\n"
               "  end Main;\n"
               "end Program;\n"),
        "no member `Tag` on type `Animal`"));
}

// ---------------------------------------------------------------------------
// fix-forward (rev-c64 F1 / F4). spec §14.5 (v0.361): with an explicit list
// each argument converts to the written T "at the argument conversion site
// as usual"; §5.1 gives a class no implicit conversion to an unrelated class.
// And §14.2 / §14.5 judge the bound `where T: IComparable<T>` AT T.

namespace {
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
           "    using var o := new Other(2);\n" +
           line +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}
const char* kNoConvOther =
    "argument of type `Animal` is not implicitly convertible to the type "
    "argument `Other` of `Math.";
const char* kNoConvAnimal =
    "argument of type `Other` is not implicitly convertible to the type "
    "argument `Animal` of `Math.";
}  // namespace

// rev-c64 q7: `Math.Min<Other>(d, e).Z` over two `Animal`s. a9049a9be typed
// the call `Other` and read `Animal.K` as `Other.Z` (printed 1).
BEZEL_TEST(sema_math_min_explicit_result_type_10171, min_unrelated_class_t_operand_not_convertible_rejected_spec_14_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Min<Other>(d, e).Z.ToString());\n")),
        kNoConvOther));
}

// rev-c64 q12: the same gap with the result unused; admitted on c57's tip too
// (the pre-existing half: nothing compared the operands with T).
BEZEL_TEST(sema_math_min_explicit_result_type_10171, min_unrelated_class_t_result_unused_rejected_spec_14_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg("    var m := Math.Min<Other>(d, e);\n"
                               "    Console.WriteLine(\"x\");\n")),
        kNoConvOther));
}

// Only the THIRD `Clamp` operand fails to convert (a check that reads the
// first operand alone, as the arm's bound tests do, admits it).
BEZEL_TEST(sema_math_min_explicit_result_type_10171, clamp_third_operand_not_convertible_rejected_spec_14_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot(animalOtherProg(
            "    Console.WriteLine(Math.Clamp<Animal>(d, e, o).K.ToString());\n")),
        kNoConvAnimal));
}

// rev-c64 q8 (F4): `Math.Min<Animal>(d, e)` over two `Dog`s, where only `Dog`
// implements `IComparable<Dog>` and `Animal` reaches no `IComparable`. T =
// Animal fails the bound (§14.2, §14.5); the operand's own conformance does
// not satisfy it. Admitted on c57's tip and on a9049a9be.
BEZEL_TEST(sema_math_min_explicit_result_type_10171, min_base_class_t_without_icomparable_rejected_spec_14_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        runAot("module P;\n"
               "public class Animal\n"
               "  public K: int;\n"
               "  public constructor(k: int) this.K := k; end constructor;\n"
               "end Animal;\n"
               "public class Dog: Animal, IComparable<Dog>\n"
               "  public constructor(k: int) base(k); end constructor;\n"
               "  public method CompareTo(other: Dog): int => this.K - other.K;\n"
               "end Dog;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    using var d := new Dog(3);\n"
               "    using var e := new Dog(1);\n"
               "    Console.WriteLine(Math.Min<Animal>(d, e).K.ToString());\n"
               "    return 0;\n"
               "  end Main;\n"
               "end Program;\n"),
        "type argument `Animal` does not satisfy the constraint `where T: "
        "IComparable<T>`"));
}
