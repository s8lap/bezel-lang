// Regression tests for issue #9991 -- `Math.Min` / `Math.Max` over a CLASS whose
// comparison witness is NOT declared at the class's own type (an interface the
// class converts to, or a base class), with a foreign `CompareTo(int)` declared
// FIRST.
//
// SPEC. stdlib §2.2 (v0.361): `Math.Min`/`Math.Max` order by `T`'s `CompareTo`
// (§2.8: `a.CompareTo(b) > 0` means a > b). Spec §14.2 rule 2 (v0.361): the
// type conforms to `IComparable<R>` by declaring the MATCHING member, the
// overload whose parameter IS `R` (§11.2 T -> T? widening admitted); §22.6:
// overloads are legal. Every program uses a REVERSED order (`other.V - this.V`),
// so Min(0,2) = 2 and Max(0,2) = 0.
//
// DEFECT. The base Math arm fell back to the FIRST `CompareTo` by name when the
// witness was not at the class's own type, picked `CompareTo(int)` and called
// it with a class operand: "Call parameter type does not match function
// signature ... IR verification failed (malformed IR emitted)". MEASURED on
// base r30-c1 by the re-review (rev2-c21): all four rows below abort.
//
// The admitting twins (green on base) live in the conformance corpus
// candidates, not here (owner 2026-11-12).
//
// fix #10071 (§14.2 rule 1, §14.5 *Constraints*, stdlib §2.8, v0.361): every
// call below WRITES its type argument. Inferred, `Math.Min(c0, c1)` binds
// `T = Node` (resp. `T = D`), and neither conforms to `IComparable<T>` at that
// T: `Node` reaches `IComparable<IFoo>` only, `D` inherits `IComparable<B>`
// only, and IComparable is invariant -- the inferred spelling is refused (as
// `Array<Node>.Min()` / `Array<D>.Min()` always were). At `T = IFoo` (rule 3)
// and `T = B` (rule 1) the bound holds; the operands keep their class static
// type in the class arm, so the witness lookup this suite pins is still the
// one exercised (the IFoo rows read `Key()`, the member `T = IFoo` declares).

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

// Class `Node: IFoo` declaring `CompareTo(int)` first and `CompareTo(IFoo?)`. Expected stdout "2 0\n".
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           class_node_with_int_overload_first_and_nullable_interface_witness) {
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
    "  public static method Main(): int\n"
    "    using var c0 := new Node(0);\n"
    "    using var c1 := new Node(2);\n"
    "    using var c2 := new Node(1);\n"
    "    Console.WriteLine(Math.Min<IFoo>(c0, c1).Key().ToString() + \" \" + Math.Max<IFoo>(c0, c1).Key().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2 0\n");
}

// Class `Node: IFoo` declaring `CompareTo(int)` first and `CompareTo(IFoo)`. Expected stdout "2 0\n".
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           class_node_with_int_overload_first_and_interface_witness) {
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
    "  public method CompareTo(other: IFoo): int => other.Key() - this.V;\n"
    "end Node;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c0 := new Node(0);\n"
    "    using var c1 := new Node(2);\n"
    "    using var c2 := new Node(1);\n"
    "    Console.WriteLine(Math.Min<IFoo>(c0, c1).Key().ToString() + \" \" + Math.Max<IFoo>(c0, c1).Key().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2 0\n");
}

// Static type `D` inheriting `CompareTo(B)` from base `B` that declares `CompareTo(int)` first. Expected stdout "0 2\n".
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           class_inheriting_witness_from_base_with_int_overload_first) {
    auto r = runAot(std::string(
    "module P;\n"
    "class B: IComparable<B>\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: B): int => other.V - this.V;\n"
    "end B;\n"
    "class D: B\n"
    "  public constructor(v: int) base(v); end constructor;\n"
    "end D;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c0 := new D(0);\n"
    "    using var c1 := new D(2);\n"
    "    using var c2 := new D(1);\n"
    "    Console.WriteLine(Math.Max<B>(c0, c1).V.ToString() + \" \" + Math.Min<B>(c0, c1).V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0 2\n");
}

// Static type `D` inheriting `CompareTo(B?)` from base `B` that declares `CompareTo(int)` first. Expected stdout "0 2\n".
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           class_inheriting_nullable_witness_from_base_with_int_overload_first) {
    auto r = runAot(std::string(
    "module P;\n"
    "class B: IComparable<B>\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: B?): int => other!.V - this.V;\n"
    "end B;\n"
    "class D: B\n"
    "  public constructor(v: int) base(v); end constructor;\n"
    "end D;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c0 := new D(0);\n"
    "    using var c1 := new D(2);\n"
    "    Console.WriteLine(Math.Max<B>(c0, c1).V.ToString() + \" \" + Math.Min<B>(c0, c1).V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0 2\n");
}

