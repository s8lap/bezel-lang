// fix #10171 -- `Math.Min<T>` / `Max<T>` with an explicit type-argument list
// is of type T (stdlib §2.2: `Min<T>(a: T, b: T): T`; spec §14.5: the explicit
// list binds T, v0.361), not of the operands' type. The base typed
// `Math.Min<IFoo>(c0, c1)` as `Node`, so overload resolution (§22.6) on the
// result chose `Describe(x: Node)`; at T = IFoo only `Describe(x: IFoo)` is
// applicable (an `IFoo` does not implicitly convert to `Node`, §5.1).
//
// The class declares an overloaded `CompareTo` (`CompareTo(int)` first), so
// the row also runs the witness lookup at T = IFoo: it must call
// `CompareTo(IFoo?)` (§14.2 rule 2, §11.2), with the reversed order
// `other.Key() - this.V`, so Min(0, 2) is the Key-2 node.
//
// MEASURED on the base (r44-c57-min-witness @ 115d9e95e): "node node node".

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

BEZEL_TEST(math_minmax_explicit_result_type_10171,
           explicit_iface_result_selects_iface_overload_stdlib_2_2) {
    auto r = runAot(std::string(
        "module P;\n"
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
        "  public static method Describe(x: Node): string => \"node\";\n"
        "  public static method Describe(x: IFoo): string => \"ifoo\" + x.Key().ToString();\n"
        "  public static method Main(): int\n"
        "    using var c0 := new Node(0);\n"
        "    using var c1 := new Node(2);\n"
        "    Console.WriteLine(Describe(Math.Min<IFoo>(c0, c1)) + \" \" + "
        "Describe(Math.Max<IFoo>(c0, c1)) + \" \" + Describe(c0));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("ifoo2 ifoo0 node\n"));
}

// ---------------------------------------------------------------------------
// fix-forward (rev-c64 F1 / F2).

namespace {
bool rejectedWith10171(const bezel::test::JitResult& r,
                       const std::string& needle) {
    if (!bezel::test::failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}
}  // namespace

// rev-c64 q11 (F1): `Node: IComparable<Node>` does NOT implement `IBar`, so
// `Math.Min<IBar>(c0, c1)` has operands with no §5.1 conversion to T and is
// refused (spec §14.5, v0.361: each argument converts to the explicit T at its
// argument conversion site). a9049a9be typed the call `IBar` and called
// `Bark()` through a `Node`: an ASan SEGV (a zero-page read in `main`).
BEZEL_TEST(math_minmax_explicit_result_type_10171,
           iface_t_not_implemented_by_operand_rejected_spec_14_5) {
    auto r = runAot(std::string(
        "module P;\n"
        "interface IBar: IComparable<IBar>\n"
        "  method Bark(): int;\n"
        "end IBar;\n"
        "class Node: IComparable<Node>\n"
        "  public V: int;\n"
        "  public constructor(v: int) this.V := v; end constructor;\n"
        "  public method CompareTo(other: Node): int => this.V - other.V;\n"
        "end Node;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var c0 := new Node(4);\n"
        "    using var c1 := new Node(2);\n"
        "    Console.WriteLine(Math.Min<IBar>(c0, c1).Bark().ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    BEZEL_EXPECT_TRUE(rejectedWith10171(
        r, "argument of type `Node` is not implicitly convertible to the type "
           "argument `IBar` of `Math.Min`"));
}

// rev-c64 q2 (F2): ENUM operands at an interface T, `enum E: IFoo` (spec §14.2
// admits it; §5.1 / §8.6 convert an enum to an interface by boxing). c57's tip
// printed "1 0"; a9049a9be typed the call `IFoo` while codegen still yielded
// the unboxed enum, so the WriteLine failed to lower and printed nothing.
BEZEL_TEST(math_minmax_explicit_result_type_10171,
           enum_operands_at_iface_t_boxed_at_use_spec_5_1) {
    auto r = runAot(std::string(
        "module P;\n"
        "interface IFoo: IComparable<IFoo>\n"
        "  method Key(): int;\n"
        "end IFoo;\n"
        "enum E: IFoo\n"
        "  Lo, Hi;\n"
        "  public method Key(): int => int(this);\n"
        "  public method CompareTo(other: IFoo): int => int(this) - other.Key();\n"
        "end E;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var m: IFoo := Math.Max<IFoo>(E.Lo, E.Hi);\n"
        "    Console.WriteLine(m.Key().ToString() + \" \" + "
        "Math.Min<IFoo>(E.Lo, E.Hi).Key().ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1 0\n"));
}
