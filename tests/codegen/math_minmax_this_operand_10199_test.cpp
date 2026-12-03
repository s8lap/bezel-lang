// fix #10199 -- `Math.Min(this, other)` / `Math.Max(this, other)` /
// `Math.Clamp(this, lo, hi)` over a CLASS operand written `this` (stdlib §2.2:
// `Min<T>(a: T, b: T): T where T: IComparable<T>`; spec §14.5 binds T = the
// enclosing class; §14.2 rule 1: the class declares `CompareTo`). A `this`
// operand carries no published expression type, so the comparator lookup found
// nothing: the call degraded to a zero/null result with only the #2491
// warning, or was refused by the #2786 guard.
//
// stdlib §2.2 (`Math`) fixes the result: `Min(a, b)` is `a` when `a.CompareTo(b) <= 0`,
// else `b`; `Max(a, b)` is `a` when `a.CompareTo(b) >= 0`, else `b`.
//
// NARROW: `Math.Min(this, other).K` (a member read DIRECTLY on the result) and
// `var s := Math.Min(this, other)` still type the CALL as the `int`
// placeholder in sema (`ExprTC::typeCall` reads `ctx_.exprType` of the first
// argument, which is null for `this`); reported on the issue. The rows below
// type the result through a declared local / parameter.
//
// MEASURED on the base (r30-c1 @ d4677f6d5): each method prints 0 with the
// #2491 warning, or the build is refused (#2786).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

// x.K = 3, y.K = 5 (natural order). A: Min(this, y) = x -> 3. B: Max(this, y)
// = y -> 5. C: identity of Min(this, y) is `this` -> 1. D: Max(y, this) -> y
// -> 5 (the `this`-second spelling). E: Clamp(this, lo=4, hi=6) = lo -> 4.
BEZEL_TEST(math_minmax_this_operand_10199,
           this_as_operand_selects_per_compareto_stdlib_2_2) {
    auto r = runAot(std::string(
        "module P;\n"
        "public class Node: IComparable<Node>\n"
        "  public K: int;\n"
        "  public constructor(k: int) this.K := k; end constructor;\n"
        "  public method CompareTo(other: Node): int => this.K - other.K;\n"
        "  public static method Show(n: Node): int => n.K;\n"
        "  public method A(other: Node): int => Node.Show(Math.Min(this, other));\n"
        "  public method B(other: Node): int\n"
        "    var s: Node := Math.Max(this, other);\n"
        "    return s.K;\n"
        "  end B;\n"
        "  public method C(other: Node): int\n"
        "    var s: Node := Math.Min(this, other);\n"
        "    if s = this then return 1; end if;\n"
        "    return 2;\n"
        "  end C;\n"
        "  public method D(other: Node): int\n"
        "    var s: Node := Math.Max(other, this);\n"
        "    return s.K;\n"
        "  end D;\n"
        "  public method E(lo: Node, hi: Node): int\n"
        "    var s: Node := Math.Clamp(this, lo, hi);\n"
        "    return s.K;\n"
        "  end E;\n"
        "end Node;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var x := new Node(3);\n"
        "    using var y := new Node(5);\n"
        "    using var lo := new Node(4);\n"
        "    using var hi := new Node(6);\n"
        "    Console.WriteLine(x.A(y).ToString() + \" \" + x.B(y).ToString() + \" \" + "
        "x.C(y).ToString() + \" \" + x.D(y).ToString() + \" \" + "
        "x.E(lo, hi).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3 5 1 5 4\n"));
}

// The generic-class shape from the issue: `class C<U>: IComparable<C<U>>`.
// The receiver type is the ACTIVE instantiation (§14.1).
BEZEL_TEST(math_minmax_this_operand_10199,
           this_operand_in_generic_class_spec_14_1) {
    auto r = runAot(std::string(
        "module P;\n"
        "public class C<U>: IComparable<C<U>>\n"
        "  public K: int;\n"
        "  public constructor(k: int) this.K := k; end constructor;\n"
        "  public method CompareTo(other: C<U>): int => this.K - other.K;\n"
        "  public static method Show(n: C<U>): int => n.K;\n"
        "  public method A(other: C<U>): int => C<U>.Show(Math.Min(this, other));\n"
        "  public method B(other: C<U>): int\n"
        "    var s: C<U> := Math.Max(this, other);\n"
        "    return s.K;\n"
        "  end B;\n"
        "end C;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var x := new C<int>(3);\n"
        "    using var y := new C<int>(5);\n"
        "    Console.WriteLine(x.A(y).ToString() + \" \" + x.B(y).ToString() + \" \" + "
        "y.A(x).ToString() + \" \" + y.B(x).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3 5 3 5\n"));
}
