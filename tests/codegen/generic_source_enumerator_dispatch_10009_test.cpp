// Regression tests for #10009, #10897, #10898, #10899, #10939, #9910, #8473 and #3522: a
// `for` or a stdlib §5 terminal over a user source drives the enumerator that
// `GetEnumerator` returned, whatever its class.
//
// Per §29.2 and §29.11 (v0.366) the loop calls `MoveNext` and `Current` of the
// returned object; per §12.1 the `GetEnumerator` that runs is the override of the
// source's own class; per §14.1 and §14.2 each instantiation of a generic class
// has members of its own.
//
// Before the fix the compiler listed the classes that `GetEnumerator` could
// return and compared descriptors at run time. A class that the list did not have
// stopped the program, or its object was driven as one of another class.
// Every row fails on the base (staging 5fc50384b, and again 2fe326155); the
// comment on a row says how.

#include "support/aot_result_asserts.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

namespace {

// `EnT<T>` holds the `T` first, so the offset of `_i` depends on `T` and a
// member that runs at the wrong instantiation reads the wrong field.
const std::string kEnumerators = R"bzl(module Conf;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class EnT<T>: IEnumerator<int>
  private _v: T;
  private _i: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnT;
public class EnV<T>: IEnumerator<T>
  private _v: T;
  private _i: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnV;
public class Mk
  public static method M(): owned IEnumerator<int>
    return new EnT<string>("q");
  end M;
end Mk;
public class Use
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method S(s: IEnumerable<string>): string
    var t := "";
    for var x in s do t := t + x; end for;
    return t;
  end S;
end Use;
)bzl";

// `body` makes `GetEnumerator` of the generic source.
std::string genericSource(const std::string& body) {
    return R"bzl(public class GSrc<T>: IEnumerable<int>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return )bzl" + body + R"bzl(;
  end GetEnumerator;
end GSrc;
)bzl";
}

const std::string kElementSource = R"bzl(public class GS<T>: IEnumerable<T>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<T>
    return new EnV<T>(_tag);
  end GetEnumerator;
end GS;
)bzl";

// Runs `body` 200 times and prints on the first turn: `W(value)`.
std::string loop200(const std::string& body) {
    return R"bzl(public class Program
  public static first: bool := true;
  public static method W(s: string)
    if first then Console.Write(s + " "); end if;
  end W;
  public static method Main()
    for var turn in 0..<200 do
)bzl" + body + R"bzl(
      first := false;
    end for;
    Console.WriteLine();
  end Main;
end Program;
)bzl";
}

// The direct `for`, the terminal and the view of the source `name`.
std::string three(const std::string& name) {
    return "      var n_" + name + " := 0;\n      for var x in " + name +
           " do n_" + name + " := n_" + name + " + x; end for;\n      W(n_" +
           name + ".ToString()); W(" + name + ".Sum().ToString()); W(Use.F(" +
           name + ").ToString());\n";
}

void expectClean(const std::string& classes, const std::string& body,
                 const std::string& out) {
    auto r = bezel::test::runAotChecked(kEnumerators + classes + loop200(body));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// #10009. An override returns `EnB` where the generic source returns `EnT<int>`,
// and the other way round. Base: `EnT` driven as `EnB`, or the reverse.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, override_of_a_generic_source) {
    expectClean(genericSource("new EnT<int>(0)") + R"bzl(
public class GDer: GSrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end GDer;
)bzl",
                "      var a: GSrc<int> := new GDer(1);\n" + three("a") +
                    "      var b: GSrc<int> := new GSrc<int>(1);\n" + three("b"),
                "30 30 30 6 6 6 \n");
}

// #10009. Three levels, each with its own enumerator class, through every static
// type. Base: some levels stop at run time.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, three_levels_of_overrides) {
    expectClean(genericSource("new EnT<T>(_tag)") + R"bzl(
public class Mid<T>: GSrc<T>
  public constructor(tag: T) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end Mid;
public class Leaf: Mid<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<string>("w");
  end GetEnumerator;
end Leaf;
)bzl",
                "      var a: GSrc<int> := new Mid<int>(1);\n" + three("a") +
                    "      var b: GSrc<int> := new Leaf(1);\n" + three("b") +
                    "      var c: Mid<int> := new Leaf(1);\n" + three("c") +
                    "      var d := new Leaf(1);\n" + three("d"),
                "30 30 30 6 6 6 6 6 6 6 6 6 \n");
}

// #10009. An abstract source has no enumerator class of its own.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, abstract_generic_source) {
    expectClean(R"bzl(public abstract class ASrc<T>: IEnumerable<int>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public abstract method GetEnumerator(): owned IEnumerator<int>;
end ASrc;
public class D1: ASrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<string>("a");
  end GetEnumerator;
end D1;
public class D2: ASrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end D2;
)bzl",
                "      var a: ASrc<int> := new D1(1);\n" + three("a") +
                    "      var b: ASrc<int> := new D2(1);\n" + three("b"),
                "6 6 6 30 30 30 \n");
}

// #10009, §29.2: `break`, `return` and an exception each dispose the enumerator.
// Base: it leaks.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, early_exits_dispose_the_enumerator) {
    expectClean(genericSource("new EnT<T>(_tag)") + R"bzl(
public class GDer: GSrc<string>
  public constructor() base("s"); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<int>(3);
  end GetEnumerator;
end GDer;
public class X
  public static method R(s: GSrc<string>): int
    for var x in s do
      if x >= 2 then return x; end if;
    end for;
    return 0;
  end R;
  public static method Th(s: GSrc<string>): int
    try
      for var x in s do
        if x >= 2 then throw new InvalidOperationException("e"); end if;
      end for;
    catch e: InvalidOperationException =>
      return 1;
    end try;
    return 0;
  end Th;
end X;
)bzl",
                R"bzl(
      var a: GSrc<string> := new GSrc<string>("a" + turn.ToString());
      var b: GSrc<string> := new GDer();
      W(X.R(a).ToString()); W(X.R(b).ToString());
      W(X.Th(a).ToString()); W(X.Th(b).ToString());
      for var x in a do break; end for;
      for var x in b do break; end for;
      W(a.First().ToString()); W(b.First().ToString());
)bzl",
                "2 2 1 1 1 1 \n");
}

// §14.1: a subclass inherits `GetEnumerator` through a closed generic base, so
// the enumerator is `EnV<string>`. Base: stops at run time.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, inherited_through_a_closed_generic_base) {
    expectClean(kElementSource + R"bzl(
public class Mid: GS<string>
  public constructor(tag: string) base(tag); end constructor;
end Mid;
)bzl",
                R"bzl(
      var a := new Mid("m" + (turn * 0).ToString());
      var t := "";
      for var x in a do t := t + x; end for;
      W(t); W(a.Count().ToString()); W(Use.S(a));
)bzl",
                "m0m0 2 m0m0 \n");
}

// §14.1: the source's type argument is the method's type parameter.
// Base: heap-buffer-overflow at `string`.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, inside_a_generic_method) {
    expectClean(genericSource("new EnT<T>(_tag)") + R"bzl(
public class H
  public static method D<U>(s: GSrc<U>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n * 100 + s.Sum();
  end D;
end H;
)bzl",
                R"bzl(
      var a: GSrc<int> := new GSrc<int>(1);
      var b: GSrc<string> := new GSrc<string>("z" + turn.ToString());
      W(H.D<int>(a).ToString()); W(H.D<string>(b).ToString());
)bzl",
                "606 606 \n");
}

// §14.2: two instantiations of one source in a program.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, two_instantiations_of_one_source) {
    expectClean(genericSource("new EnT<T>(_tag)"),
                "      var b := new GSrc<string>(\"z\");\n" + three("b") +
                    "      var a := new GSrc<int>(1);\n" + three("a"),
                "6 6 6 6 6 6 \n");
}

// §14.1: the override's own type parameter, with another name than the source's
// and with the same name but another argument. Base: driven as `EnB`.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, generic_override_binds_its_own_parameter) {
    expectClean(genericSource("new EnB()") + R"bzl(
public class G1<U>: GSrc<U>
  public constructor(tag: U) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<U>(_tag);
  end GetEnumerator;
end G1;
public class G2<T>: GSrc<string>
  private _k: T;
  public constructor(k: T) base("s"); _k := k; end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<T>(_k);
  end GetEnumerator;
end G2;
)bzl",
                "      var a: GSrc<int> := new G1<int>(1);\n" + three("a") +
                    "      var b: GSrc<string> := new G2<int>(1);\n" + three("b"),
                "6 6 6 6 6 6 \n");
}

// #10897: the class that a helper returns is in no signature. Base: stops.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, helper_returns_the_enumerator_10897) {
    expectClean(genericSource("new EnB()") + R"bzl(
public class NSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return Mk.M();
  end GetEnumerator;
end NSrc;
public class GDer: GSrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return Mk.M();
  end GetEnumerator;
end GDer;
)bzl",
                "      var a := new NSrc();\n" + three("a") +
                    "      var b: GSrc<int> := new GDer(1);\n" + three("b"),
                "6 6 6 6 6 6 \n");
}

// #10898: a generic subclass overrides a source that is not generic. Base: stops.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, generic_override_of_a_plain_source_10898) {
    expectClean(R"bzl(public class NSrc: IEnumerable<int>
  public constructor() end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end NSrc;
public class ND<U>: NSrc
  private _k: U;
  public constructor(k: U) base(); _k := k; end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<U>(_k);
  end GetEnumerator;
end ND;
)bzl",
                "      var a: NSrc := new ND<int>(1);\n" + three("a") +
                    "      var b: NSrc := new ND<string>(\"k\");\n" + three("b") +
                    "      var c := new NSrc();\n" + three("c"),
                "6 6 6 6 6 6 30 30 30 \n");
}

// #10899: `IEnumerable<T>` at `string`, then at other instantiations.
// Base: stops.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, element_of_type_T_at_each_instantiation_10899) {
    expectClean(kElementSource, R"bzl(
      var a: GS<string> := new GS<string>("a" + (turn * 0).ToString());
      var t := "";
      for var x in a do t := t + x; end for;
      W(t); W(Use.S(a));
      var b: GS<int> := new GS<int>(3);
      var v: IEnumerable<int> := b;
      W(v.Sum().ToString()); W(Use.F(b).ToString());
      var c: GS<long> := new GS<long>(5000000000L);
      var n := 0L;
      for var x in c do n := n + x; end for;
      W(n.ToString()); W(c.Sum().ToString());
)bzl",
                "a0a0 a0a0 6 6 10000000000 10000000000 \n");
}

// #9910, §28.9: `Current` builds a new string for each element, and the loop
// releases it. Base: one leak per element.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, fresh_string_elements_are_released_9910) {
    expectClean(R"bzl(public class EnS: IEnumerator<string>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: string => "b" + _i.ToString();
end EnS;
public class SS: IEnumerable<string>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new EnS();
  end GetEnumerator;
end SS;
public class X
  public static method R(s: SS): string
    for var x in s do
      if x = "b3" then return x; end if;
    end for;
    return "none";
  end R;
end X;
)bzl",
                R"bzl(
      var s := new SS();
      var t := "";
      for var x in s do
        if x = "b2" then continue; end if;
        if x = "b4" then break; end if;
        t := t + x;
      end for;
      W(t); W(X.R(s)); W(Use.S(s));
)bzl",
                "b1b3 b3 b1b2b3b4 \n");
}

// #8473, §28.2 and §29.2: the conversion to `IEnumerable<int>` calls no
// `GetEnumerator`, and the loop disposes the one enumerator that it makes. Base:
// `2 2 1`, one enumerator from the conversion and one from the loop.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, one_enumerator_for_each_loop_8473) {
    expectClean(R"bzl(public class Counts
  public static made: int := 0;
  public static freed: int := 0;
  public static sources: int := 0;
end Counts;
public class MyE: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i;
  destructor Counts.freed := Counts.freed + 1; end destructor;
end MyE;
public class MyS: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new MyE();
  end GetEnumerator;
  destructor Counts.sources := Counts.sources + 1; end destructor;
end MyS;
)bzl",
                R"bzl(
      do
        using var s: IEnumerable<int> := new MyS();
        for var x in s do W(x.ToString()); end for;
      end;
      W(Counts.made.ToString()); W(Counts.freed.ToString());
      W(Counts.sources.ToString());
)bzl",
                "1 2 1 1 1 \n");
}

// §11.2 and §29.2: `MoveNext(n: int)` and a base class's private `MoveNext` and
// `Current` are other members than the ones that implement `IEnumerator<int>`.
// Base: the compiler takes the first member by name, and the call of
// `MoveNext(n: int)` with one argument fails the IR verification.
BEZEL_TEST(generic_source_enumerator_dispatch_10009, members_that_implement_the_interface) {
    expectClean(R"bzl(public class Over: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(n: int): bool
    _i := _i + n;
    return _i <= 3;
  end MoveNext;
  public method MoveNext(): bool
    return this.MoveNext(1);
  end MoveNext;
  public property Current: int => _i;
end Over;
public class Hidden
  private _h: int := 0;
  public constructor() end constructor;
  private method MoveNext(): bool
    _h := _h + 1;
    return _h <= 9;
  end MoveNext;
  private method Current(): int => 100;
  public method Touch(): int
    if this.MoveNext() then return this.Current(); end if;
    return 0;
  end Touch;
end Hidden;
public class Shown: Hidden, IEnumerator<int>
  private _i: int := 0;
  public constructor() base(); end constructor;
  public method MoveNext(step: int): bool
    _i := _i + step;
    return _i <= 3;
  end MoveNext;
  public method MoveNext(): bool
    return this.MoveNext(1);
  end MoveNext;
  public property Current: int => _i;
end Shown;
public class SOver: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Over();
  end GetEnumerator;
end SOver;
public class SShown: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Shown();
  end GetEnumerator;
end SShown;
)bzl",
                "      using var a := new SOver();\n" + three("a") +
                    "      using var b := new SShown();\n" + three("b"),
                "6 6 6 6 6 6 \n");
}

// #10939, §11.2 and §29.2: `GetEnumerator(tag: string)` is another member than
// the one that implements `IEnumerable<int>`, also when it is declared first.
// Asked of the loop, the terminal, the view, a type parameter bound by the
// interface and the explicit call. Base and 795faaa73: the compiler takes the
// first `GetEnumerator` by name and the IR verification fails.
BEZEL_TEST(generic_source_enumerator_dispatch_10009,
           get_enumerator_past_an_overload_declared_first_10939_spec_11_2) {
    expectClean(R"bzl(public class SPar: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(tag: string): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnT<int>(0);
  end GetEnumerator;
end SPar;
public class Bound
  public static method G<T>(s: T): int where T: IEnumerable<int>
    using var e := s.GetEnumerator();
    var n := 0;
    while e.MoveNext() do n := n + e.Current; end while;
    return n;
  end G;
end Bound;
)bzl",
                "      using var a := new SPar();\n" + three("a") + R"bzl(      W(Bound.G(a).ToString());
      using var e := a.GetEnumerator();
      var m := 0;
      while e.MoveNext() do m := m + e.Current; end while;
      W(m.ToString());
)bzl",
                "6 6 6 6 6 \n");
}

// #10939, §11.2 and §12.1: the same with virtual members. `V1` overrides the
// overload only, so its `GetEnumerator()` is the one of `V0`. 795faaa73: the
// slot of `GetEnumerator(n: int)` is called without its argument, and every
// number is 30, the sum of `EnB`.
BEZEL_TEST(generic_source_enumerator_dispatch_10009,
           virtual_get_enumerator_past_an_overload_10939_spec_12_1) {
    expectClean(R"bzl(public class V0: IEnumerable<int>
  public constructor() end constructor;
  public virtual method GetEnumerator(n: int): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnT<int>(0);
  end GetEnumerator;
end V0;
public class V1: V0
  public constructor() base(); end constructor;
  public override method GetEnumerator(n: int): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end V1;
)bzl",
                "      using var a := new V0();\n" + three("a") +
                    "      using var b := new V1();\n" + three("b") +
                    "      using var c: V0 := new V1();\n" + three("c"),
                "6 6 6 6 6 6 6 6 6 \n");
}

// #10939's own class, §11.2 and stdlib `ICollection<T>`: a user collection with
// the overload first, in a loop and as an `IEnumerable<int>`. Base and
// 795faaa73: the IR verification fails.
BEZEL_TEST(generic_source_enumerator_dispatch_10009,
           collection_get_enumerator_past_an_overload_10939_spec_11_2) {
    expectClean(R"bzl(public class L: ICollection<int>
  public constructor() end constructor;
  public method GetEnumerator(tag: string): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
  public pure property Count: int => 3;
  public property IsReadOnly: bool => true;
  public method Add(item: int) end Add;
  public method Clear() end Clear;
  public method Contains(item: int): bool => item = 3;
  public method Remove(item: int): bool => false;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnT<int>(0);
  end GetEnumerator;
end L;
)bzl",
                R"bzl(      using var l := new L();
      var n := 0;
      for var x in l do n := n + x; end for;
      W(n.ToString()); W(Use.F(l).ToString());
)bzl",
                "6 6 \n");
}

// #3522, §29.1 and §29.2: a class gives the enumerator of its own array, and the
// program has no enumerator class, so no `kEnumerators` here. Base: "not yet
// implemented: codegen for this for statement".
BEZEL_TEST(generic_source_enumerator_dispatch_10009, enumerator_of_an_owned_field_3522) {
    auto r = bezel::test::runAotChecked(R"bzl(module M;
public class Bag: IEnumerable<int>
  private owned _items: Array<int>;
  public constructor(a: int, b: int)
    _items := new Array<int>(2, a);
    _items[1] := b;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return _items.GetEnumerator();
  end GetEnumerator;
end Bag;
public class Main
  public static method Main(): int
    using var b1 := new Bag(1, 2);
    var n := 0;
    for var x in b1 do n := n + x; end for;
    Console.WriteLine($"direct n={n}");
    return 0;
  end Main;
end Main;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "direct n=3\n");
}

// Review rv-10009-r3, F1; §8.6 and §11.2. A record that implements
// `IEnumerable<int>` is a value, and a view holds a pointer to an object. The
// program is refused, as on the base; that such a source cannot be enumerated
// yet is a defect of its own. A boundary control, green on the base: it is red
// when `userEnumerable` takes a type of any kind, which wrote the record over
// the fields of the view (heap-buffer-overflow under ASan). When a record
// source runs, this row becomes its output.
BEZEL_TEST(generic_source_enumerator_dispatch_10009,
           record_source_is_refused_not_written_over_a_view_spec_8_6) {
    auto r = bezel::test::runAotChecked(kEnumerators + R"bzl(public record Rc(S: string, Y: int): IEnumerable<int>
  public method GetEnumerator(): owned IEnumerator<int> => new EnT<int>(S.Length + Y);
end Rc;
public class Program
  public static method Main()
    for var turn in 0..<200 do
      var r := new Rc("ab" + turn.ToString(), 8);
      var n := Use.F(r) + Use.F(new Rc("cd" + turn.ToString(), 9));
      if turn = 0 then Console.WriteLine(n); end if;
    end for;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeNotRuntime(r));
}

// Reviews rv-10009-r6, F11, and round 7, F13; #11323; §36.5 rows 1 and 4. The
// loop takes the call of a function value with a plain return slot for a
// lend. An inferred slot is plain also where sema could not tell what the
// body hands over: the whole-value binding of an owning match, and in `Outs`
// the recipient of an `out` argument whose slot sema does not read (a
// constructor's, a built-in member's behind `?.`). Such a call keeps the
// answer it had before this fix (the loop disposes its source), wherever the
// value goes inside the member: a second variable, a local of another lambda,
// a reassignment, a `??`, a local of the binding, and in `Sum` an `if` and a
// `??` whose other arm has a written type. A boundary control, green on the
// base: it is red (LeakSanitizer) when the call line does not read
// `TypeRef::inferredReturnNotDecided`, when the mark stays on the type of the
// one lambda instead of the member (four of the loops in `Main`), when a
// join with a written type drops it (the loops in `Sum`), and when such an
// `out` recipient keeps its old record (the loops in `Outs`).
BEZEL_TEST(generic_source_enumerator_dispatch_10009,
           undecided_inferred_slot_keeps_its_source_disposed_spec_36_5) {
    auto r = bezel::test::runAotChecked(kEnumerators + R"bzl(public class Coll: IEnumerable<int>
  private _pad: string := "pad" + 1.ToString();
  public method GetEnumerator(): owned IEnumerator<int> => new EnB();
end Coll;
public class Holder
  private owned _a: Coll := new Coll();
  public property First: Coll => _a;
end Holder;
public class Mc
  public static method Make(): owned Coll => new Coll();
end Mc;
public class KOut
  public constructor(out owned a: Coll?)
    a := new Coll();
  end constructor;
end KOut;
public class Program
  public static method Sum(p: () -> Coll, q: (() -> Coll)?, turn: int): int
    var nd := lambda() => do case Mc.Make() of var b => do return b; end end case; end;
    var g := (if turn < 0 then p else nd);
    var n := 0;
    for var x in g() do n := n + x; end for;
    var c := q ?? nd;
    for var x in c() do n := n + x; end for;
    return n;
  end Sum;
  public static method Outs(): int
    var n := 0;
    var k1 := lambda() => do var w: Coll? := null; var k := new KOut(out w); return w!; end;
    for var x in k1() do n := n + x; end for;
    using var st := new OwningStack<Coll>();
    st.Push(new Coll());
    var sq: OwningStack<Coll>? := st;
    var k2 := lambda() => do var w: Coll? := null; sq?.TryPop(out w); return w!; end;
    for var x in k2() do n := n + x; end for;
    return n;
  end Outs;
  public static method Main()
    var acc := 0;
    for var turn in 0..<200 do
      using var h := new Holder();
      var lend := lambda() => h.First;
      var nd := lambda() => do case Mc.Make() of var b => do return b; end end case; end;
      for var x in nd() do acc := acc + x; end for;
      var g := nd;
      for var x in g() do acc := acc + x; end for;
      var w := lambda() => do var q := nd(); return q; end;
      for var x in w() do acc := acc + x; end for;
      var r := lend;
      r := nd;
      for var x in r() do acc := acc + x; end for;
      var gn := (if turn < 0 then lend else null);
      var c := gn ?? nd;
      for var x in c() do acc := acc + x; end for;
      var p := lambda() => do case Mc.Make() of var b => do var q := b; return q; end end case; end;
      for var x in p() do acc := acc + x; end for;
      acc := acc + Program.Sum(lend, null, turn);
      acc := acc + Program.Outs();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "60000\n");
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "AddressSanitizer"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "LeakSanitizer"));
}
