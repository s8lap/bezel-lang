// Issue #10906: a class whose CompareTo is inherited from a generic base and
// takes K1?, as the element of Sort and the key of the sorted collections.
//
// The rules (v0.368): §11.2 admits T? where IComparable<T> has T, §14.2 rule 1
// admits the inherited member, and stdlib §4.4 / §4.17 order by it. On the base
// the comparator called the erased template, and the compiler aborted: "Call
// parameter type does not match function signature!".

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

std::string out(const std::string& body) {
    auto r = runAot(R"(module M;
interface IHasK
  method K(): int;
end IHasK;
class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0?;
  public V: int;
  public method CompareTo(other: K1?): int
    if other is null then return 1; end;
    return this.V - other.K();
  end CompareTo;
end B;
class Item: B<long, Item>, IHasK
  public A: int;
  public constructor(a: int) this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end Item;
public class Program
  public static method Main(): int
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
)" + body + "    return 0;\n  end Main;\nend Program;\n");
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

}  // namespace

BEZEL_TEST(comparator_nullable_compareto_param_10906, array_sort) {
    BEZEL_EXPECT_EQ(out(R"(
    var arr := new Array<Item>();
    arr.Add(x); arr.Add(y); arr.Add(z);
    arr.Sort();
    for var e in arr do Console.WriteLine(e.A.ToString()); end for;
)"), "1\n2\n3\n");
}

BEZEL_TEST(comparator_nullable_compareto_param_10906, sorted_set) {
    BEZEL_EXPECT_EQ(out(R"(
    var s := new SortedSet<Item>();
    s.Add(x); s.Add(y); s.Add(z);
    for var e in s do Console.WriteLine(e.A.ToString()); end for;
)"), "1\n2\n3\n");
}

// §14.2, stdlib §5 (`OrderBy<TKey> … where TKey: IComparable<TKey>`): K<string>
// implements IComparable<int>, so it is not a key. A call that names the key's
// type is refused in sema (#10936); Q has no bound, so the thunk decides. On the
// base the compiler aborted.
BEZEL_TEST(comparator_nullable_compareto_param_10906, a_witness_at_another_type_is_refused) {
    auto r = runAot(R"(module M;
public class K<T>: IComparable<int>
  public X: T;
  public V: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; end constructor;
  public method CompareTo(other: int): int => this.V - other;
end K;
public class G
  public static method Run<Q>(l: Array<Q>)
    for var e in l.OrderBy(lambda(q) => q) do Console.WriteLine("x"); end for;
  end Run;
end G;
public class Program
  public static method Main(): int
    using var a := new K<string>("a", 3);
    using var b := new K<string>("b", 1);
    var arr := new Array<K<string>>();
    arr.Add(a); arr.Add(b);
    G.Run<K<string>>(arr);
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, ".bzl:"), 1);
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "`K` cannot be ordered here"), 1);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "an ordering key must implement `IComparable<K>` (§14.2, stdlib §5)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:"));
}

// §11.2: only a `public` member implements an interface member. The private one
// of the base matches IComparable<Item> exactly and reverses the order. A
// control: green on the base, red when the lookup of the witness does not read
// the visibility.
BEZEL_TEST(comparator_nullable_compareto_param_10906, private_member_of_a_base_is_not_the_witness) {
    auto r = runAot(R"(module M;
class Pb
  public N: int;
  public constructor(n: int) this.N := n; end constructor;
  private method CompareTo(other: Item): int => other.N - this.N;
  public method Use(o: Item): int => this.CompareTo(o);
end Pb;
class Item: Pb, IComparable<Item>
  public constructor(n: int) base(n); end constructor;
  public method CompareTo(other: Item?): int
    if other is null then return 1; end;
    return this.N - other.N;
  end CompareTo;
end Item;
public class Program
  public static method Main(): int
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    var s := new SortedSet<Item>();
    s.Add(x); s.Add(y); s.Add(z);
    for var e in s do Console.WriteLine(e.N.ToString()); end for;
    var arr := new Array<Item>();
    arr.Add(x); arr.Add(y); arr.Add(z);
    arr.Sort();
    for var e in arr do Console.WriteLine(e.N.ToString()); end for;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n2\n3\n1\n2\n3\n");
}
