// Codegen — #1779 / §21.4 / §29.1 / §29.2 (v0.366): `for var x in xs` where
// `xs` has STATIC type a user interface that extends `IEnumerable<T>`,
// implemented by TWO OR MORE types with DISTINCT `GetEnumerator` methods (a
// truly polymorphic collection).
//
// Per §29.2 the loop over a source that "implements `IEnumerable<T>` through
// inheritance" calls `source.GetEnumerator()`, and per §11.2 the member that
// runs is the one the object's own class declares. Each class that is a source
// names its `GetEnumerator` in its interface table (the source table of
// `EnumeratorDispatch`), and the loop calls it through the object.
//
// Before the fix the compiler refused such a loop with a diagnostic that named
// #1779 ("for-in over interface ... is polymorphic"), because no single static
// call is sound. Every row is refused without the fix, but the two controls:
// `shared_getenumerator_still_devirtualizes` and
// `generic_record_behind_an_interface_stays_refused_6096`.

#include "support/aot_result_asserts.hpp"   // fix #3895: diagnosticMessageContains
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// Shared preamble — two distinct enumerator classes implementing IEnumerator<int>,
// plus a user interface extending IEnumerable<int> with two implementing classes
// each defining their OWN distinct GetEnumerator (returning the respective
// enumerator type). This is the genuinely-polymorphic case from #1779.
const char* kBase =
    "module M; "
    "class IntRangeEnumA: IEnumerator<int> "
    "  private lo: int; private hi: int; private cur: int; "
    "  public constructor(lo: int, hi: int) this.lo:=lo; this.hi:=hi; cur:=lo-1; end constructor; "
    "  public method MoveNext(): bool cur:=cur+1; return cur<=hi; end MoveNext; "
    "  public property Current: int get => cur; end Current; "
    "end IntRangeEnumA; "
    "class IntRangeEnumB: IEnumerator<int> "
    "  private lo: int; private hi: int; private cur: int; "
    "  public constructor(lo: int, hi: int) this.lo:=lo; this.hi:=hi; cur:=lo-1; end constructor; "
    "  public method MoveNext(): bool cur:=cur+1; return cur<=hi; end MoveNext; "
    "  public property Current: int get => cur*10; end Current; "
    "end IntRangeEnumB; "
    "interface IMyColl: IEnumerable<int> end IMyColl; "
    "class CollA: IMyColl "
    "  protected lo: int; protected hi: int; "
    "  public constructor(lo: int, hi: int) this.lo:=lo; this.hi:=hi; end constructor; "
    "  public method GetEnumerator(): IEnumerator<int> return new IntRangeEnumA(lo, hi); end GetEnumerator; "
    "end CollA; "
    "class CollB: IMyColl "
    "  protected lo: int; protected hi: int; "
    "  public constructor(lo: int, hi: int) this.lo:=lo; this.hi:=hi; end constructor; "
    "  public method GetEnumerator(): IEnumerator<int> return new IntRangeEnumB(lo, hi); end GetEnumerator; "
    "end CollB; ";

// Two enumerators that differ in what they yield, the interface, and two
// classes that implement it with a `GetEnumerator` each.
const std::string kDecls = R"bzl(module P;
public class EnA: IEnumerator<int>
  private _lo: int; private _hi: int; private _cur: int;
  public constructor(lo: int, hi: int) _lo := lo; _hi := hi; _cur := lo - 1; end constructor;
  public method MoveNext(): bool _cur := _cur + 1; return _cur <= _hi; end MoveNext;
  public property Current: int => _cur;
end EnA;
public class EnB: IEnumerator<int>
  private _lo: int; private _hi: int; private _cur: int;
  public constructor(lo: int, hi: int) _lo := lo; _hi := hi; _cur := lo - 1; end constructor;
  public method MoveNext(): bool _cur := _cur + 1; return _cur <= _hi; end MoveNext;
  public property Current: int => _cur * 10;
end EnB;
public interface IColl: IEnumerable<int> end IColl;
public class CollA: IColl
  protected _lo: int; protected _hi: int;
  public constructor(lo: int, hi: int) _lo := lo; _hi := hi; end constructor;
  public method GetEnumerator(): owned IEnumerator<int> return new EnA(_lo, _hi); end GetEnumerator;
end CollA;
public class CollB: IColl
  protected _lo: int; protected _hi: int;
  public constructor(lo: int, hi: int) _lo := lo; _hi := hi; end constructor;
  public method GetEnumerator(): owned IEnumerator<int> return new EnB(_lo, _hi); end GetEnumerator;
end CollB;
)bzl";

// `Program.Sum` is the loop under test. `body` runs 100 times, so that an
// enumerator or a source that is not disposed shows as a leak.
std::string program(const std::string& classes, const std::string& body,
                    const std::string& loop =
                        "for var x in xs do t := t + x; end for;") {
    return kDecls + classes + R"bzl(public class Program
  public static method Sum(xs: IColl): int
    var t := 0;
    )bzl" + loop + R"bzl(
    return t;
  end Sum;
  public static method Main(): int
    var acc := 0;
    for var ix in 0..<100 do
)bzl" + body + R"bzl(
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)bzl";
}

void expectClean(const std::string& source, const std::string& out) {
    auto r = bezel::test::runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// #1779, the issue's program: the object is a `CollA`, whose enumerator
// yields 1, 2, 3. Was `polymorphic_source_rejected_with_specific_diag`, which
// pinned the refusal. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, polymorphic_source_runs_getenumerator_of_first_class_spec_29_2) {
    auto r = runAot(
        std::string(kBase) +
        "class C "
        "  public static method Sum(xs: IMyColl): int "
        "    var t := 0; "
        "    for var x in xs do t := t + x; end; "
        "    return t; "
        "  end Sum; "
        "  public static method Main(): int "
        "    using var a := new CollA(1, 3); "
        "    return C.Sum(a); "
        "  end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors() == false);
    BEZEL_EXPECT_EQ(r.exitCode, 6);  // 1 + 2 + 3
}

// #1779: the same loop over a `CollB`, whose enumerator yields ten times as
// much. Was `polymorphic_source_diag_independent_of_named_value`, which pinned
// the refusal. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, polymorphic_source_runs_getenumerator_of_second_class_spec_29_2) {
    auto r = runAot(
        std::string(kBase) +
        "class C "
        "  public static method Sum(xs: IMyColl): int "
        "    var t := 0; "
        "    for var x in xs do t := t + x; end; "
        "    return t; "
        "  end Sum; "
        "  public static method Main(): int "
        "    using var b := new CollB(1, 3); "
        "    return C.Sum(b); "
        "  end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors() == false);
    BEZEL_EXPECT_EQ(r.exitCode, 60);  // 10 + 20 + 30
}

// §14.1: each instantiation of a generic implementer has a `GetEnumerator` of
// its own. `_tag` comes first, so the offset of `_n` depends on `T`, and the
// function of another instantiation reads the wrong field. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, generic_implementer_at_two_instantiations_spec_14_1) {
    expectClean(program(R"bzl(public class GColl<T>: IColl
  private _tag: T; private _n: int;
  public constructor(tag: T, n: int) _tag := tag; _n := n; end constructor;
  public method GetEnumerator(): owned IEnumerator<int> return new EnA(1, _n); end GetEnumerator;
end GColl;
)bzl",
                        R"bzl(      using var g := new GColl<byte>(1, 3); using var h := new GColl<string>("q", 2); using var b := new CollB(1, 1);
      acc := acc + Program.Sum(g) + Program.Sum(h) + Program.Sum(b);)bzl"),
                "1900\n");
}

// §12.1: an override runs for an object of the subclass, and a subclass that
// declares no `GetEnumerator` runs the inherited one. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, virtual_override_and_inherited_getenumerator_spec_12_1) {
    expectClean(program(R"bzl(public class CollV: IColl
  public constructor() end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int> return new EnA(1, 2); end GetEnumerator;
end CollV;
public class CollW: CollV
  public constructor() base(); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int> return new EnB(1, 2); end GetEnumerator;
end CollW;
public class CollC: CollA
  public constructor(lo: int, hi: int) base(lo, hi); end constructor;
end CollC;
)bzl",
                        R"bzl(      using var v := new CollV(); using var w := new CollW(); using var c := new CollC(1, 1);
      acc := acc + Program.Sum(v) + Program.Sum(w) + Program.Sum(c);)bzl"),
                "3400\n");
}

// §29.2, §28.3: a source that nothing else owns is disposed with the loop,
// and also when its `GetEnumerator` throws. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, owned_temporary_source_is_disposed_spec_29_2) {
    expectClean(program(R"bzl(public class CollT: IColl
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int> throw new InvalidOperationException("no"); end GetEnumerator;
end CollT;
public class Mk
  public static method Make(k: int): owned IColl
    if k mod 4 = 0 then return new CollT(); end;
    if k mod 2 = 0 then return new CollA(1, 3); end;
    return new CollB(1, 3);
  end Make;
end Mk;
)bzl",
                        R"bzl(      try
        for var x in Mk.Make(ix) do acc := acc + x; end for;
      catch e: InvalidOperationException =>
        acc := acc + 1;
      end try;)bzl"),
                "3175\n");
}

// §29.1: an implementer that is its own enumerator. The loop runs its
// `Dispose` and does not reclaim it; its owner does. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, self_returning_implementer_spec_29_1) {
    expectClean(program(R"bzl(public class CollS: IColl, IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool _i := _i + 1; return _i <= 2; end MoveNext;
  public property Current: int => _i;
  public method GetEnumerator(): IEnumerator<int> return this; end GetEnumerator;
end CollS;
)bzl",
                        R"bzl(      using var s := new CollS(); using var b := new CollB(1, 1);
      acc := acc + Program.Sum(s) + Program.Sum(b);)bzl"),
                "1300\n");
}

// §29.7: `break` and `return` leave the loop through the disposal of the
// enumerator. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, break_and_return_dispose_the_enumerator_spec_29_7) {
    expectClean(program("",
                        R"bzl(      using var a := new CollA(1, 3); using var b := new CollB(1, 3);
      acc := acc + Program.Sum(a) + Program.Sum(b);)bzl",
                        R"bzl(for var x in xs do
      if x >= 20 then return t; end;
      if x = 2 then break; end;
      t := t + x;
    end for;)bzl"),
                "1100\n");
}

// §8.6: a record that implements the interface is a boxed value behind it,
// and its `GetEnumerator` takes the value inside the box. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, boxed_record_implementer_spec_8_6) {
    expectClean(program(R"bzl(public record RColl(N: int): IColl
  public method GetEnumerator(): owned IEnumerator<int> return new EnB(1, N); end GetEnumerator;
end RColl;
public class Mk
  public static method Make(k: int): owned IColl
    if k mod 2 = 0 then return new RColl(2); end;
    return new CollA(1, 1);
  end Make;
end Mk;
)bzl",
                        R"bzl(      for var x in Mk.Make(ix) do acc := acc + x; end for;)bzl"),
                "1550\n");
}

// §8.6, §29.2: the record is boxed at the call, for a parameter that the
// callee only loops over, and the caller releases the box after the call.
// Base: refused. With the source table and without the read in
// `ParamEscapeWalker`, the box leaks (2400 bytes in 100 allocations).
BEZEL_TEST(iface_ienumerable_poly_for_1779, boxed_record_argument_is_released_spec_8_6) {
    expectClean(program(R"bzl(public record RColl(N: int): IColl
  public method GetEnumerator(): owned IEnumerator<int> return new EnB(1, N); end GetEnumerator;
end RColl;
)bzl",
                        R"bzl(      using var a := new CollA(1, 3); var r := new RColl(2);
      acc := acc + Program.Sum(a) + Program.Sum(r) + Program.Sum(new RColl(1));)bzl"),
                "4600\n");
}

// §29.2, §14.1: the element is the `T` of the `IEnumerable<T>` that a generic
// interface extends, at the instantiation of the receiver. `GB<T>` has a field
// before `_v`, so its `GetEnumerator` is not that of `GA<T>`. Base: refused.
BEZEL_TEST(iface_ienumerable_poly_for_1779, generic_interface_element_and_string_element_spec_14_1) {
    expectClean(R"bzl(module P;
public class EnG<T>: IEnumerator<T>
  private _i: int := 0; private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool _i := _i + 1; return _i <= 2; end MoveNext;
  public property Current: T => _v;
end EnG;
public interface ISeq<T>: IEnumerable<T> end ISeq;
public class GA<T>: ISeq<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T> return new EnG<T>(_v); end GetEnumerator;
end GA;
public class GB<T>: ISeq<T>
  private _pad: byte := 0; private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T> return new EnG<T>(_v); end GetEnumerator;
end GB;
public class Program
  public static method SumL(xs: ISeq<long>): long
    var t: long := 0;
    for var x in xs do t := t + x; end for;
    return t;
  end SumL;
  public static method Cat(xs: ISeq<string>): string
    var t := "";
    for var x in xs do t := t + x; end for;
    return t;
  end Cat;
  public static method Main(): int
    var acc: long := 0;
    for var ix in 0..<100 do
      using var a := new GA<long>(5); using var b := new GB<long>(6);
      using var c := new GA<string>("p" + ix.ToString()); using var d := new GB<string>("q");
      acc := acc + Program.SumL(a) + Program.SumL(b);
      if Program.Cat(c) + Program.Cat(d) = "p" + ix.ToString() + "p" + ix.ToString() + "qq" then acc := acc + 1; end;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)bzl",
                "2300\n");
}

// Review rv-10009-r3, round 5, F7 (a). An abstract class lists the interface
// and leaves `GetEnumerator` to its subclass (§12.5 lets an abstract class
// leave members open; the spec does not say whether an interface member may
// be one). Nothing changes for such a program: the class has no source table
// and is no error, and an object is of the subclass, which has its own.
// Base: refused (#1779). A compile error for every source class without an
// entry refused the declaration alone.
BEZEL_TEST(iface_ienumerable_poly_for_1779, class_that_leaves_get_enumerator_to_its_subclass_spec_12_5) {
    expectClean(program(R"bzl(public abstract class Open: IColl
  public method Tag(): string => "open";
end Open;
public class Leaf: Open
  public method GetEnumerator(): owned IEnumerator<int> return new EnA(1, 3); end GetEnumerator;
end Leaf;
)bzl",
                        R"bzl(      using var l := new Leaf();
      using var b := new CollB(1, 2);
      var d := 0;
      for var x in l do d := d + x; end for;
      acc := acc + Program.Sum(l) + Program.Sum(b) + d;)bzl"),
                "4200\n");
}

// Review round 5, F7 (b), §4.7: the element is `()`. A source has its table
// whatever its element is, and the loop stores the element as its
// placeholder. Base: the loop over the interface is refused (#1779); the
// direct loop ran, and was refused when the element had to have a size.
BEZEL_TEST(iface_ienumerable_poly_for_1779, unit_element_spec_4_7) {
    expectClean(R"bzl(module P;
public interface IUnits: IEnumerable<()> end IUnits;
public class Two: IUnits
  public method GetEnumerator(): owned IEnumerator<()>
    yield return ();
    yield return ();
  end GetEnumerator;
end Two;
public class Three: IUnits
  public method GetEnumerator(): owned IEnumerator<()>
    yield return ();
    yield return ();
    yield return ();
  end GetEnumerator;
end Three;
public class Program
  public static method Count(xs: IUnits): int
    var n := 0;
    for var x in xs do n := n + 1; end for;
    return n;
  end Count;
  public static method Main(): int
    var acc := 0;
    for var ix in 0..<100 do
      using var a := new Two();
      using var b := new Three();
      var d := 0;
      for var u in a do d := d + 1; end for;
      acc := acc + Program.Count(a) + Program.Count(b) + d;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)bzl",
                "700\n");
}

// Review round 5, F8, §10: an enum's member takes the value itself, where a
// record's takes the address of its bytes, so the box of an enum hands its
// payload over by value. An enum with a `GetEnumerator` of its own meaning
// that implements nothing has no source table at all. Base: refused (#1779).
// With the address passed for every boxed value: IR verification failed.
BEZEL_TEST(iface_ienumerable_poly_for_1779, enum_source_takes_its_value_spec_10) {
    expectClean(program(R"bzl(public enum Shade: IColl
  Light, Dark;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnA(1, (if this = Shade.Dark then 3 else 2));
  end GetEnumerator;
end Shade;
public enum Plain
  One;
  public method GetEnumerator(): string => "own";
end Plain;
)bzl",
                        R"bzl(      acc := acc + Program.Sum(Shade.Light) + Program.Sum(Shade.Dark) + Plain.One.GetEnumerator().Length;)bzl"),
                "1200\n");
}

// Review round 5, F10, §29.2 and §28.3: the loop disposes its source only
// when the source expression produced it. An element of an array or of a
// dictionary, the result of a method or of a property that lends a field,
// `??`, `as` with `!` and an `if` over borrows all name a value that has an
// owner; each loop runs twice or beside another use of the same object, so a
// source disposed under its owner is read again. Base: refused (#1779); with
// one implementer, or when every unnamed expression counts as an owned
// temporary: heap-use-after-free.
BEZEL_TEST(iface_ienumerable_poly_for_1779, borrowed_source_expressions_are_not_disposed_spec_28_3) {
    expectClean(program(R"bzl(public class Holder
  private owned _a: IColl := new CollA(1, 3);
  private owned _b: IColl := new CollB(1, 2);
  public method Pick(first: bool): IColl
    if first then return _a; end if;
    return _b;
  end Pick;
  public property First: IColl => _a;
end Holder;
)bzl",
                        R"bzl(      using var h := new Holder();
      using var a := new CollA(1, 3);
      using var b := new CollB(1, 2);
      var arr: Array<IColl> := [a, b];
      var d: Dictionary<string, IColl> := new Dictionary<string, IColl>();
      d["k"] := b;
      var none: IColl? := null;
      var o: Object := a;
      for var x in arr[1] do acc := acc + x; end for;
      for var x in arr[1] do acc := acc + x; end for;
      for var x in d["k"] do acc := acc + x; end for;
      for var x in h.Pick(true) do acc := acc + x; end for;
      for var x in h.Pick(false) do acc := acc + x; end for;
      for var x in h.First do acc := acc + x; end for;
      for var x in (none ?? a) do acc := acc + x; end for;
      for var x in (o as IColl)! do acc := acc + x; end for;
      for var x in (if ix mod 2 = 0 then arr[0] else arr[1]) do acc := acc + x; end for;
      acc := acc + Program.Sum(arr[0]);)bzl"),
                "16800\n");
}

// §36.4 *Producers*, §29.2: the rows of the table that PRODUCE the object,
// each as the source of a loop, which then disposes it: `move` of a local of
// an interface type, of a class type and of a nullable type, `??`, `if` and
// `case` over calls that announce `owned`, a call through a function value
// that announces `owned`, a binding atom over `new`. Base: refused (#1779).
// With a rule that takes for a producer only `new`, a method call that
// announces `owned` and a join of such over a class type (this fix before
// its repair), every loop here runs right and leaks its source: 800
// allocations in the 100 turns.
BEZEL_TEST(iface_ienumerable_poly_for_1779, produced_source_expressions_are_disposed_spec_36_4) {
    expectClean(program(R"bzl(public class Mk
  public static method Make(k: int): owned IColl
    if k mod 2 = 0 then return new CollA(1, 3); end if;
    return new CollB(1, 2);
  end Make;
  public static method Maybe(k: int): owned IColl?
    if k mod 2 = 0 then return null; end if;
    return new CollA(1, 3);
  end Maybe;
end Mk;
)bzl",
                        R"bzl(      var a: IColl := new CollA(1, 3);
      for var x in move a do acc := acc + x; end for;
      var b := new CollB(1, 2);
      for var x in move b do acc := acc + x; end for;
      var c: IColl? := Mk.Maybe(1);
      for var x in (move c)! do acc := acc + x; end for;
      for var x in (Mk.Maybe(ix) ?? Mk.Make(1)) do acc := acc + x; end for;
      for var x in (if ix mod 2 = 0 then Mk.Make(0) else Mk.Make(1)) do acc := acc + x; end for;
      for var x in (case ix mod 2 of 0 => Mk.Make(0), _ => Mk.Make(1)) do acc := acc + x; end for;
      var f: () -> owned IColl := lambda() => new CollA(1, 3);
      for var x in f() do acc := acc + x; end for;
      for var x in (var k := 3; new CollA(1, k)) do acc := acc + x; end for;)bzl"),
                "10800\n");
}

// §36.5, §36.4: a built-in member has no declaration to read, and what it
// announces is known: the members that hand an element out of an owning
// collection (`Pop`) and the `Result` of an `OwningTask<T>` (§30.3) produce
// the object, and the loop disposes it; every other one lends (`First()`,
// `Last()`, `GetOrNull`, the `Value` of an entry, `Peek()`, the `Result` of a
// `Task<T>`), and each of those loops runs twice or beside the owner. Base:
// refused (#1779). With every member read taken for a lend (this fix at its
// second handback) the `Result` of the `OwningTask` leaks, 100 allocations;
// with every built-in member taken for a producer, as before this fix, the
// lent elements are freed under their owners (heap-use-after-free on the
// base with one implementer).
BEZEL_TEST(iface_ienumerable_poly_for_1779, built_in_member_sources_lend_or_produce_spec_36_5) {
    expectClean(program(R"bzl(public class Mk
  public static method Make(k: int): owned IColl
    if k mod 2 = 0 then return new CollA(1, 3); end if;
    return new CollB(1, 2);
  end Make;
end Mk;
public class As
  public static async method Owning(): OwningTask<IColl>
    return new CollA(1, 3);
  end Owning;
  public static async method Shared(): Task<IColl>
    return new CollA(1, 3);
  end Shared;
end As;
)bzl",
                        R"bzl(      using var a := new CollA(1, 3);
      using var b := new CollB(1, 2);
      var c: Array<IColl> := [a, b];
      var d: Dictionary<string, IColl> := new Dictionary<string, IColl>();
      d["k"] := b;
      var st: Stack<IColl> := new Stack<IColl>();
      st.Push(a);
      var os: OwningStack<IColl> := new OwningStack<IColl>();
      os.Push(Mk.Make(0));
      os.Push(Mk.Make(1));
      for var x in c.First() do acc := acc + x; end for;
      for var x in c.Last() do acc := acc + x; end for;
      for var x in c.First() do acc := acc + x; end for;
      for var x in d.GetOrNull("k")! do acc := acc + x; end for;
      for var x in d.GetOrNull("k")! do acc := acc + x; end for;
      for var e in d do
        for var x in e.Value do acc := acc + x; end for;
      end for;
      for var x in st.Peek() do acc := acc + x; end for;
      for var x in st.Peek() do acc := acc + x; end for;
      for var x in os.Peek() do acc := acc + x; end for;
      for var x in os.Pop() do acc := acc + x; end for;
      for var x in os.Pop() do acc := acc + x; end for;
      using var t := As.Shared();
      for var x in t.Result do acc := acc + x; end for;
      for var x in t.Result do acc := acc + x; end for;
      var ot := As.Owning();
      for var x in ot.Result do acc := acc + x; end for;)bzl"),
                "22800\n");
}

// Review round 5, F9: the box of a generic record has a wrong field layout
// (#6096, #6188), so its `GetEnumerator` would read garbage. Where a generic
// record is all that implements the interface, the loop stays refused, as on
// the base. A control, green on the base: it is red when such a box gets a
// source table (the loop then printed `4` for 9, or crashed). When the layout
// is repaired, this row becomes the output `9`.
BEZEL_TEST(iface_ienumerable_poly_for_1779, generic_record_behind_an_interface_stays_refused_6096) {
    auto r = bezel::test::runAotChecked(R"bzl(module P;
public interface IBag<T>: IEnumerable<T> end IBag;
public record Pair<T>(A: T, B: T): IBag<T>
  public method GetEnumerator(): owned IEnumerator<T>
    yield return A;
    yield return B;
  end GetEnumerator;
end Pair;
public class Program
  public static method Sum(xs: IBag<long>): long
    var t := 0L;
    for var x in xs do t := t + x; end for;
    return t;
  end Sum;
  public static method Main(): int
    Console.WriteLine(Program.Sum(new Pair<long>(4L, 5L)));
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "not yet implemented: codegen for this for statement"));
}

// #1779 regression guard: the implementers SHARE a GetEnumerator (a base
// class with the GetEnumerator, subclasses inheriting it). The loop compiled
// before the source table (the #1776 devirtualization) and still runs: the
// object is asked here as everywhere.
BEZEL_TEST(iface_ienumerable_poly_for_1779, shared_getenumerator_still_devirtualizes) {
    auto r = runAot(
        std::string("module M; "
        "class IntRangeEnum: IEnumerator<int> "
        "  private lo: int; private hi: int; private cur: int; "
        "  public constructor(lo: int, hi: int) this.lo:=lo; this.hi:=hi; cur:=lo-1; end constructor; "
        "  public method MoveNext(): bool cur:=cur+1; return cur<=hi; end MoveNext; "
        "  public property Current: int get => cur; end Current; "
        "end IntRangeEnum; "
        "interface IMyColl: IEnumerable<int> end IMyColl; "
        "class CollBase: IMyColl "
        "  protected lo: int; protected hi: int; "
        "  public constructor(lo: int, hi: int) this.lo:=lo; this.hi:=hi; end constructor; "
        "  public method GetEnumerator(): IEnumerator<int> return new IntRangeEnum(lo, hi); end GetEnumerator; "
        "end CollBase; "
        "class CollA: CollBase "
        "  public constructor(lo: int, hi: int) base(lo, hi); end constructor; "
        "end CollA; "
        "class CollB: CollBase "
        "  public constructor(lo: int, hi: int) base(lo, hi); end constructor; "
        "end CollB; "
        "class C "
        "  public static method Sum(xs: IMyColl): int "
        "    var t := 0; "
        "    for var x in xs do t := t + x; end; "
        "    return t; "
        "  end Sum; "
        "  public static method Main(): int "
        "    using var a := new CollA(1, 3); "
        "    using var b := new CollB(1, 3); "
        "    return C.Sum(a) + C.Sum(b); "  // 6 + 60 = 66 (A's Current*1, B inherits same)
        "  end Main; end C;"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors() == false);
    BEZEL_EXPECT_EQ(r.exitCode, 12);  // (1+2+3) + (1+2+3) = 12
}