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
