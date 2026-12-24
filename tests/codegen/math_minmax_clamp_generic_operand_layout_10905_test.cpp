// Issue #10905: Math.Min, Math.Max and Math.Clamp in a generic function, over a
// generic class or record that declares its own CompareTo.
//
// The rules (v0.368): stdlib §2.2 orders by T's CompareTo, and §14.1 makes that
// member the one of the operand's own instantiation. The base called the erased
// template, which reads each field at the placeholder layout.
//
// Every row compares stdout; its comment gives what the base printed.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

std::string out(const std::string& decls, const std::string& body) {
    auto r = runAot("module M;\n" + decls + R"(
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, lo: Q, hi: Q): Q where Q: IComparable<Q> => Math.Clamp(v, lo, hi);
end G;
public class Program
  public static method Main(): int
)" + body + "    return 0;\n  end Main;\nend Program;\n");
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

const char* const kClass = R"(
class C<U>: IComparable<C<U>>
  public T0: U;
  public A: int;
  public constructor(t: U, a: int) this.T0 := t; this.A := a; end constructor;
  public method CompareTo(other: C<U>): int => this.A - other.A;
end C;
)";

}  // namespace

// Base: 3 3.
BEZEL_TEST(math_minmax_clamp_generic_operand_layout_10905, min_over_a_generic_class) {
    BEZEL_EXPECT_EQ(out(kClass, R"(
    using var x := new C<long>(7L, 3);
    using var y := new C<long>(8L, 1);
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
)"), "1\n1\n");
}

// Base: 1 1 1.
BEZEL_TEST(math_minmax_clamp_generic_operand_layout_10905, max_and_clamp_over_a_generic_class) {
    BEZEL_EXPECT_EQ(out(kClass, R"(
    using var x := new C<long>(7L, 3);
    using var y := new C<long>(8L, 1);
    using var z := new C<long>(9L, 2);
    Console.WriteLine(G.Hi(x, y).A.ToString());
    Console.WriteLine(G.Hi(y, x).A.ToString());
    Console.WriteLine(G.Cl(x, y, z).A.ToString());
)"), "3\n3\n2\n");
}

// Base: 3 1 3.
BEZEL_TEST(math_minmax_clamp_generic_operand_layout_10905, generic_record) {
    BEZEL_EXPECT_EQ(out(R"(
record R<U>(T0: U, A: int): IComparable<R<U>>
  public method CompareTo(other: R<U>): int => this.A - other.A;
end R;
)", R"(
    var x := new R<long>(7L, 3);
    var y := new R<long>(8L, 1);
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
    var s := new R<string>("q", 3);
    var t := new R<string>("r", 1);
    Console.WriteLine(G.Lo(s, t).A.ToString());
)"), "1\n1\n1\n");
}

// Base: SIGSEGV, from a string field read at the wrong offset.
BEZEL_TEST(math_minmax_clamp_generic_operand_layout_10905, string_field_of_a_generic_class) {
    BEZEL_EXPECT_EQ(out(R"(
class C<U>: IComparable<C<U>>
  public T0: U;
  public N: string;
  public A: int;
  public constructor(t: U, a: int, n: string) this.T0 := t; this.A := a; this.N := n; end constructor;
  public method CompareTo(other: C<U>): int => this.N.Length - other.N.Length;
end C;
)", R"(
    using var x := new C<long>(7L, 3, "abc");
    using var y := new C<long>(8L, 1, "a");
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
)"), "1\n1\n");
}
