// fix #10192 -- `Math.Min/Max/Clamp<IFoo>(a, b)` over operands whose class
// reaches `IFoo` through a SUB-interface (`Node: IBaz`, `IBaz: IFoo`,
// `IFoo: IComparable<IFoo>`). Sema admits the call (§14.2 rule 3: `IFoo` has
// `IComparable<IFoo>` in its extension chain; §5.1: `Node` and `IBaz` convert
// to `IFoo`; §14.5: each argument converts to the explicit T at its argument
// conversion site). Codegen refused it with "could not lower a comparison ...
// exposes no CompareTo reachable from here" because the class's convertible
// set held only the interfaces its OWN clause lists (`IBaz`), and an operand
// STATICALLY typed `IBaz` was judged at `IBaz`, which has no
// `IComparable<IBaz>`.
//
// stdlib §2.2 (`Math`): "`Min(a, b)` returns `a` when `a.CompareTo(b) <= 0`", and
// "Ordering throughout is `T`'s `CompareTo` (§2.8)". The CompareTo below is
// REVERSED (`other.Key() - this.V`), so the order is observable: it is the
// user's, not the numeric one.
//
// MEASURED on the base (r30-c1 @ d4677f6d5): the call is refused at compile
// time, `r.ran` is false.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {
const char* kPrelude =
    "module P;\n"
    "interface IFoo: IComparable<IFoo>\n"
    "  method Key(): int;\n"
    "end IFoo;\n"
    "interface IBaz: IFoo\n"
    "  method Z(): int;\n"
    "end IBaz;\n"
    "class Node: IBaz\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method Key(): int => this.V;\n"
    "  public method Z(): int => this.V * 10;\n"
    "  public method CompareTo(other: IFoo): int => other.Key() - this.V;\n"
    "end Node;\n"
    "public class Program\n"
    "  public static method Main(): int\n";
const char* kPostlude =
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";
}  // namespace

// §14.2 rule 3 / §5.1: class operands, witness one interface level up.
// Reversed order: Min(4, 2) is the LARGER (Key 4), Max is the smaller (2),
// Clamp(3, low 4, high 2) under the reversed order keeps 3.
BEZEL_TEST(math_minmax_iface_chain_10192,
           class_operands_via_sub_interface_min_max_clamp_spec_14_2_rule_3) {
    auto r = runAot(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    using var n1 := new Node(2);\n"
        "    using var n2 := new Node(3);\n"
        "    var mn := Math.Min<IFoo>(n0, n1);\n"
        "    var mx := Math.Max<IFoo>(n0, n1);\n"
        "    var cl := Math.Clamp<IFoo>(n2, n0, n1);\n"
        "    Console.WriteLine(mn.Key().ToString() + \" \" + mx.Key().ToString()"
        " + \" \" + cl.Key().ToString());\n" + kPostlude);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4 2 3\n"));
}

// §14.5: operands STATICALLY typed at the sub-interface `IBaz` are compared
// as the explicit T = IFoo (the call's bound is judged at T, not at `IBaz`).
BEZEL_TEST(math_minmax_iface_chain_10192,
           sub_interface_typed_operands_compared_as_explicit_t_spec_14_5) {
    auto r = runAot(std::string(kPrelude) +
        "    using var n0 := new Node(4);\n"
        "    using var n1 := new Node(2);\n"
        "    using var n2 := new Node(3);\n"
        "    var b0: IBaz := n0;\n"
        "    var b1: IBaz := n1;\n"
        "    var b2: IBaz := n2;\n"
        "    var mn := Math.Min<IFoo>(b0, b1);\n"
        "    var mx := Math.Max<IFoo>(b0, b1);\n"
        "    var cl := Math.Clamp<IFoo>(b2, b0, b1);\n"
        "    Console.WriteLine(mn.Key().ToString() + \" \" + mx.Key().ToString()"
        " + \" \" + cl.Key().ToString());\n" + kPostlude);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4 2 3\n"));
}
