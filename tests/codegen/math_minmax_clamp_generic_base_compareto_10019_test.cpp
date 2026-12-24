// Issues #10019 and #10008: Math.Min, Math.Max and Math.Clamp over a class whose
// CompareTo is inherited from a GENERIC base.
//
// The rules (v0.368):
//   * stdlib §2.2: the three order by the comparison of T, and a tie returns
//     the first argument.
//   * §14.2 *Interface conformance* rule 1: an implementation may be inherited.
//   * §14.1: the inherited member is the base's at the instantiation the class
//     names, so B<long, Item>.CompareTo reads its fields at B<long, Item>'s
//     layout.
//   * §11.2: an implementation may take T? where the interface has T.
//
// Every row compares stdout. On the base each program was refused with #2786
// (the member was not found), unless its comment says otherwise.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string out(const std::string& program) {
    auto r = runAot(program);
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

// A comparison that reads the receiver's field after a T-typed one, and calls
// a member of the operand: it answers wrongly unless both run at the operand's
// own instantiation.
const char* const kKeyed = R"(
interface IHasK
  method K(): int;
end IHasK;
class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0;
  public V: int;
  public constructor(t: X0) this.T0 := t; end constructor;
  public method CompareTo(other: K1): int => this.V - other.K();
end B;
class Item: B<long, Item>, IHasK
  public A: int;
  public constructor(a: int) base(77L); this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end Item;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, lo: Q, hi: Q): Q where Q: IComparable<Q> => Math.Clamp(v, lo, hi);
end G;
)";

std::string program(const std::string& decls, const std::string& body) {
    return "module M;\n" + decls +
           "public class Program\n  public static method Main(): int\n" + body +
           "    return 0;\n  end Main;\nend Program;\n";
}

}  // namespace

// ── #10019: a class over a generic base ─────────────────────────────────────

// The issue's own program. CompareTo answers 0, so Min returns its first
// argument.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, issue_repro_tie_returns_first) {
    BEZEL_EXPECT_EQ(out(program(R"(
class B2<T>: IComparable<T>
  public method CompareTo(other: T): int => 0;
end B2;
class Item2: B2<Item2>
  public A: int;
  public constructor(a: int) A := a; end constructor;
end Item2;
)", R"(
    using var x := new Item2(3);
    using var y := new Item2(1);
    Console.WriteLine(Math.Min(x, y).A.ToString());
)")), "3\n");
}

BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, min_max_clamp_at_the_base_layout) {
    BEZEL_EXPECT_EQ(out(program(kKeyed, R"(
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(Math.Min(y, x).A.ToString());
    Console.WriteLine(Math.Max(x, y).A.ToString());
    Console.WriteLine(Math.Max(y, x).A.ToString());
    Console.WriteLine(Math.Clamp(x, y, z).A.ToString());
    Console.WriteLine(Math.Clamp(y, z, x).A.ToString());
)")), "1\n1\n3\n3\n2\n2\n");
}

// The operand's static type is a type parameter: the member is resolved at the
// instantiation being emitted. The second-attempt fix ran the erased body here.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, operands_of_type_parameter_type) {
    BEZEL_EXPECT_EQ(out(program(kKeyed, R"(
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
    Console.WriteLine(G.Hi(x, y).A.ToString());
    Console.WriteLine(G.Hi(y, x).A.ToString());
    Console.WriteLine(G.Cl(x, y, z).A.ToString());
    Console.WriteLine(Math.Min(x, y).A.ToString());
)")), "1\n1\n3\n3\n2\n1\n");
}

// A string field after the T-typed one: the erased body would read a pointer
// at the wrong offset.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, string_field_after_the_type_parameter_field) {
    BEZEL_EXPECT_EQ(out(program(R"(
interface IHasK
  method K(): int;
end IHasK;
class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0;
  public Name: string;
  public constructor(t: X0, n: string) this.T0 := t; this.Name := n; end constructor;
  public method CompareTo(other: K1): int => this.Name.Length - other.K();
end B;
class Item: B<long, Item>, IHasK
  public A: int;
  public constructor(a: int, n: string) base(77L, n); this.A := a; end constructor;
  public method K(): int => this.A;
end Item;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
)", R"(
    using var x := new Item(3, "abc");
    using var y := new Item(1, "z");
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
)")), "1\n1\n1\n");
}

// Inside a generic CLASS the operand type is the class's own parameter.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, operands_of_an_enclosing_class_parameter) {
    BEZEL_EXPECT_EQ(out(program(std::string(kKeyed) + R"(
class Holder<Q> where Q: IComparable<Q>
  public F: Q;
  public constructor(f: Q) this.F := f; end constructor;
  public method Lo(o: Q): Q => Math.Min(this.F, o);
  public method Hi(o: Q): Q => Math.Max(this.F, o);
end Holder;
)", R"(
    using var x := new Item(3);
    using var y := new Item(1);
    using var h := new Holder<Item>(y);
    Console.WriteLine(h.Lo(x).A.ToString());
    Console.WriteLine(h.Hi(x).A.ToString());
)")), "1\n3\n");
}

// A virtual CompareTo dispatches to the override of the operand's runtime
// class, called directly and through a type parameter. Rev reverses the order.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, virtual_member_dispatches_to_the_override) {
    BEZEL_EXPECT_EQ(out(program(R"(
interface IHasK
  method K(): int;
end IHasK;
class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0;
  public V: int;
  public constructor(t: X0) this.T0 := t; end constructor;
  public virtual method CompareTo(other: K1): int => this.V - other.K();
end B;
class Item: B<long, Item>, IHasK
  public A: int;
  public constructor(a: int) base(77L); this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end Item;
class Rev: Item
  public constructor(a: int) base(a); end constructor;
  public override method CompareTo(other: Item): int => other.K() - this.V;
end Rev;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
)", R"(
    using var x := new Item(3);
    using var y := new Item(1);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(G.Lo(x, y).A.ToString());
    using var p: Item := new Rev(3);
    using var q: Item := new Rev(1);
    Console.WriteLine(Math.Min(p, q).A.ToString());
    Console.WriteLine(G.Lo(q, p).A.ToString());
)")), "1\n1\n3\n3\n");
}

// An abstract member is a witness too: the call dispatches to the override.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, abstract_member_dispatches_to_the_override) {
    BEZEL_EXPECT_EQ(out(program(R"(
abstract class A<T>: IComparable<T>
  public V: int;
  public abstract method CompareTo(other: T): int;
end A;
abstract class Mid<U>: A<Mid<U>>
  public W: U;
  public constructor(w: U) this.W := w; end constructor;
end Mid;
class D: Mid<long>
  public constructor(a: int) base(5L); this.V := a; end constructor;
  public override method CompareTo(other: Mid<long>): int => this.V - other.V;
end D;
)", R"(
    using var x: Mid<long> := new D(3);
    using var y: Mid<long> := new D(1);
    Console.WriteLine(Math.Min(x, y).V.ToString());
    Console.WriteLine(Math.Max(x, y).V.ToString());
)")), "1\n3\n");
}

// §14.5: a written type argument makes the call one at Item, whose witness is
// the one Leaf's own type has not (IComparable is invariant).
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, explicit_class_type_argument) {
    BEZEL_EXPECT_EQ(out(program(std::string(kKeyed) + R"(
class Leaf: Item
  public constructor(a: int) base(a); end constructor;
end Leaf;
)", R"(
    using var x := new Leaf(3);
    using var y := new Leaf(1);
    Console.WriteLine(Math.Min<Item>(x, y).A.ToString());
    Console.WriteLine(Math.Max<Item>(x, y).A.ToString());
    Console.WriteLine(Math.Clamp<Item>(x, y, y).A.ToString());
)")), "1\n3\n1\n");
}

// §11.2: the witness may take T?. For a class that is the same reference; for
// a record the operand is converted to the nullable value.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, witness_with_a_nullable_parameter) {
    BEZEL_EXPECT_EQ(out(program(R"(
interface IHasK
  method K(): int;
end IHasK;
class B<K1>: IComparable<K1> where K1: IHasK
  public V: int;
  public method CompareTo(other: K1?): int
    if other is null then return 1; end;
    return this.V - other.K();
  end CompareTo;
end B;
class Item: B<Item>, IHasK
  public A: int;
  public constructor(a: int) this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end Item;
)", R"(
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(Math.Max(y, x).A.ToString());
    Console.WriteLine(Math.Clamp(x, y, z).A.ToString());
)")), "1\n3\n2\n");
}

BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, record_witness_with_a_nullable_parameter) {
    BEZEL_EXPECT_EQ(out(program(R"(
record R<T>(t: T, v: int): IComparable<R<T>>
  public method CompareTo(other: R<T>?): int
    if other is null then return 1; end;
    return this.v - other.v;
  end CompareTo;
end R;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
)", R"(
    var x := new R<long>(9L, 3);
    var y := new R<long>(8L, 1);
    Console.WriteLine(Math.Min(x, y).v.ToString());
    Console.WriteLine(Math.Max(y, x).v.ToString());
    Console.WriteLine(G.Lo(x, y).v.ToString());
)")), "1\n3\n1\n");
}

// §27.6: a reference to the member is the same call.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, method_reference) {
    BEZEL_EXPECT_EQ(out(program(kKeyed, R"(
    using var x := new Item(3);
    using var y := new Item(1);
    var lo := Math.Min<Item>;
    var hi := Math.Max<Item>;
    var cl := Math.Clamp<Item>;
    Console.WriteLine(lo(x, y).A.ToString());
    Console.WriteLine(hi(x, y).A.ToString());
    Console.WriteLine(cl(x, y, y).A.ToString());
)")), "1\n3\n1\n");
}

// §11.2: only a `public` member implements an interface member. The private one
// of the base matches IComparable<Item> exactly and reverses the order; the
// witness is Item's own, which widens to Item?. A control: green on the base,
// red when the lookup of the witness does not read the visibility.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, private_member_of_a_base_is_not_the_witness) {
    BEZEL_EXPECT_EQ(out(program(R"(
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
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
)", R"(
    using var x := new Item(3);
    using var y := new Item(1);
    Console.WriteLine(Math.Min(x, y).N.ToString());
    Console.WriteLine(G.Lo(x, y).N.ToString());
    Console.WriteLine(Math.Max(x, y).N.ToString());
)")), "1\n1\n3\n");
}

// The same rule within one record. On the base the private overload ordered the
// operands: 3, 3.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, private_overload_of_a_record_is_not_the_witness) {
    BEZEL_EXPECT_EQ(out(program(R"(
record R(k: int): IComparable<R>
  private method CompareTo(other: R): int => other.k - this.k;
  public method CompareTo(other: R?): int => this.k - other!.k;
end R;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
)", R"(
    Console.WriteLine(Math.Min(new R(3), new R(1)).k.ToString());
    Console.WriteLine(G.Lo(new R(3), new R(1)).k.ToString());
)")), "1\n1\n");
}

// A choice may implement IComparable (§14.2 rule 7). Its receiver is passed by
// address, as a record's is.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, choice_operands_in_a_generic_function) {
    BEZEL_EXPECT_EQ(out(program(R"(
choice Ch: IComparable<Ch>
  A(n: int),
  B(n: int);
  public method N(): int => (case this of A(var n) => n, B(var n) => n);
  public method CompareTo(other: Ch): int => this.N() - other.N();
end Ch;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, lo: Q, hi: Q): Q where Q: IComparable<Q> => Math.Clamp(v, lo, hi);
end G;
)", R"(
    var x := Ch.A(3);
    var y := Ch.B(1);
    var z := Ch.B(2);
    Console.WriteLine(G.Lo(x, y).N().ToString());
    Console.WriteLine(G.Hi(y, x).N().ToString());
    Console.WriteLine(G.Cl(x, y, z).N().ToString());
)")), "1\n3\n2\n");
}

// Repeated comparisons neither leak nor over-release an operand (§28.9).
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10019, repeated_comparisons_leak_nothing) {
    auto r = runAotChecked(program(kKeyed, R"(
    var n := 0;
    for var i in 0..199 do
      using var x := new Item(3);
      using var y := new Item(1);
      n := n + Math.Min(x, y).A + Math.Max(x, y).A + G.Cl(x, y, y).A;
    end for;
    Console.WriteLine(n.ToString());
)"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1000\n");
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "LeakSanitizer"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "AddressSanitizer"));
}

// ── #10008: the base is bound to the class's own instantiation ──────────────

BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10008, generic_class_over_its_own_instantiation) {
    BEZEL_EXPECT_EQ(out(program(R"(
interface IHasK
  method K(): int;
end IHasK;
class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0?;
  public V: int;
  public method CompareTo(other: K1): int => this.V - other.K();
end B;
class C<U>: B<U, C<U>>, IHasK
  public A: int;
  public constructor(a: int) this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end C;
class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
)", R"(
    using var x := new C<long>(3);
    using var y := new C<long>(1);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(Math.Max(x, y).A.ToString());
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
)")), "1\n3\n1\n1\n");
}

// this in a generic class has the class's current instantiation as its type.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10008, this_operand_in_a_generic_class) {
    BEZEL_EXPECT_EQ(out(program(R"(
interface IHasK
  method K(): int;
end IHasK;
class B<K1>: IComparable<K1> where K1: IHasK
  public V: int;
  public method CompareTo(other: K1): int => this.V - other.K();
end B;
class C<U>: B<C<U>>, IHasK
  public W: U;
  public A: int;
  public constructor(a: int, w: U) this.A := a; this.V := a; this.W := w; end constructor;
  public method K(): int => this.A;
  public method Lo(o: C<U>): int => Math.Min(this, o).A;
  public method Hi(o: C<U>): int => Math.Max(o, this).A;
end C;
)", R"(
    using var x := new C<long>(3, 5L);
    using var y := new C<long>(1, 6L);
    Console.WriteLine(x.Lo(y).ToString());
    Console.WriteLine(x.Hi(y).ToString());
)")), "1\n3\n");
}

// §22.6: an overload declared first with another parameter type is not the
// witness.
BEZEL_TEST(math_minmax_clamp_generic_base_compareto_10008, an_earlier_overload_is_not_the_witness) {
    BEZEL_EXPECT_EQ(out(program(R"(
class B2<T>: IComparable<T>
  public V: int;
  public method CompareTo(other: string): int => 0;
  public method CompareTo(other: T): int => this.V;
end B2;
class Item2: B2<Item2>
  public A: int;
  public constructor(a: int) A := a; this.V := a; end constructor;
end Item2;
)", R"(
    using var x := new Item2(3);
    using var y := new Item2(1);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(Math.Max(x, y).A.ToString());
)")), "1\n3\n");
}
