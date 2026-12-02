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
