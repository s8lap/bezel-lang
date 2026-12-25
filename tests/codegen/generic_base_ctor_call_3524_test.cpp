// fix #3524 (§12.8 Constructor chaining, §14.1 Generic declarations, §22.7
// Constructors, §22.8 Field initializers, §22.10 Primary constructors, §22.16
// Contracts, v0.376): a constructor of a generic class ran in one of three
// forms, depending on how it was reached. An inheritance clause and the
// implicit base call ran the erased template of the base, where every type
// parameter has the size of an int. `new`, `base(...)` and `this(...)`
// lowered the body in place, in the caller's frame, without the `requires`
// check, the static constructor or the disposal of an `owned` parameter.
// Now each instantiation has one compiled constructor, and every spelling
// calls it. MEASURED on 828a0a352, per row below: IR verification failure, a
// silent wrong value, a heap-buffer-overflow, a SEGV or a leak.
//
// Rows run under AddressSanitizer, because some of the wrong stores land in
// padding and print the right value.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

void expectOutput(const std::string& src, const std::string& out) {
    auto r = bezel::test::runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

const std::string kRoot = R"(module M;
public class Root<T>
  public item: T;
  public tag: int := 7;
  public constructor(v: T) item := v; end constructor;
end Root;
)";

const std::string kPrim = R"(module M;
public class Prim<T>(p: T)
  public vp: T := p;
  public tag: int := 7;
end Prim;
)";

std::string program(const std::string& classes, const std::string& body) {
    return classes + "public class C\n  public static method Main(): int\n" +
           body + "    return 0;\n  end Main;\nend C;\n";
}

// `body` runs 200 times; the program prints the sum in `n`.
std::string loopedProgram(const std::string& classes, const std::string& body) {
    return program(classes, "    var n := 0;\n    for var i in 1 .. 200 do\n" +
                                body +
                                "    end for;\n    Console.WriteLine(n);\n");
}

}  // namespace

// The issue's program.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, issue_repro) {
    expectOutput(program(R"(module M;
public class B<T>
  public constructor(x: T) Console.WriteLine($"[{x}]"); end constructor;
end B;
public class D(): B<string>("s")
end D;
)",
                         "    using var d := new D();\n"),
                 "[s]\n");
}

// Pre-fix: IR verification failure; for `byte` alone, a silent `0 9`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, clause_into_explicit_ctor) {
    expectOutput(program(kRoot + R"(
public class Str(q: string): Root<string>(q)
end Str;
public class Any<U>(q: U): Root<U>(q)
end Any;
)",
                         R"(
    using var s := new Str("abc");
    using var l := new Any<long>(5000000000L);
    using var d := new Any<double>(2.5);
    using var b := new Any<bool>(true);
    Console.WriteLine($"{s.item} {s.tag} {l.item} {l.tag}");
    Console.WriteLine($"{d.item} {d.tag} {b.item} {b.tag}");
)"),
                 "abc 7 5000000000 7\n2.5 7 True 7\n");
}

BEZEL_TEST(codegen_generic_base_ctor_call_3524, clause_byte_silent_value) {
    expectOutput(program(kRoot + R"(
public class Any<U>(q: U): Root<U>(q)
end Any;
)",
                         R"(
    using var b := new Any<byte>(9);
    Console.WriteLine($"{b.item} {b.tag}");
)"),
                 "9 7\n");
}

// Pre-fix: `0` for `long`, heap-buffer-overflow for `bool`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           clause_into_primary_ctor_wide_value) {
    expectOutput(program(kPrim + R"(
public class Any<T>(q: T): Prim<T>(q)
end Any;
)",
                         R"(
    using var l := new Any<long>(5000000000L);
    Console.WriteLine($"{l.vp} {l.tag}");
)"),
                 "5000000000 7\n");
}

BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           clause_into_primary_ctor_narrow_value) {
    expectOutput(program(kPrim + R"(
public class Any<T>(q: T): Prim<T>(q)
end Any;
)",
                         R"(
    using var b := new Any<bool>(true);
    Console.WriteLine($"{b.vp} {b.tag}");
)"),
                 "True 7\n");
}

// The base names its parameters the other way round. Pre-fix: SEGV.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, swapped_parameter_names) {
    expectOutput(program(R"(module M;
public class B<T, U>(x: T, y: U)
  public a: T := x;
  public b: U := y;
end B;
public class D<T, U>(p: T, q: U): B<U, T>(q, p)
end D;
)",
                         R"(
    using var d := new D<string, long>("s", 5000000000L);
    Console.WriteLine($"{d.a} {d.b}");
)"),
                 "5000000000 s\n");
}

// Two generic levels: the middle one's arguments are read at the middle one's
// own instantiation. Pre-fix: `7 0` for `long`, SEGV for `string`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, two_level_clause_chain) {
    expectOutput(program(kRoot + R"(
public class Mid<V>(m: V): Root<V>(m)
end Mid;
public class Leaf<X>: Mid<X>
  public constructor(z: X) base(z); end constructor;
end Leaf;
)",
                         R"(
    using var l := new Leaf<long>(5000000000L);
    using var s := new Leaf<string>("abc");
    Console.WriteLine($"{l.item} {l.tag} {s.item} {s.tag}");
)"),
                 "5000000000 7 abc 7\n");
}

// Every constructor explicit, down to a primary one. Pre-fix: IR verification
// failure; `v` did not reach `Prim` at all.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, explicit_chain_into_primary) {
    expectOutput(program(kPrim + R"(
public class Mid<T>: Prim<T>
  public constructor(v: T) base(v); end constructor;
end Mid;
public class L1<T>: Mid<T>
  public constructor(v: T) base(v); end constructor;
end L1;
public class L2(v: string): Mid<string>(v)
end L2;
)",
                         R"(
    using var a := new Mid<string>("a");
    using var b := new L1<string>("b");
    using var c := new L2("c");
    Console.WriteLine($"{a.vp} {b.vp} {c.vp}");
)"),
                 "a b c\n");
}

// `Mid<U>: Abs<U?>`: the base's argument is itself nullable. Pre-fix: IR
// verification failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, nullable_base_argument) {
    expectOutput(program(R"(module M;
public class Root<R>
  public r: R;
  public constructor(x: R) r := x; end constructor;
end Root;
public class Abs<T>: Root<T>
  public t: T;
  public constructor(x: T) base(x); t := x; end constructor;
end Abs;
public class Mid<U>: Abs<U?>
  public constructor(x: U?) base(x); end constructor;
end Mid;
public class Mid2<V>: Mid<V>
  public constructor(x: V?) base(x); end constructor;
end Mid2;
public class L(x: long?): Mid2<long>(x)
end L;
)",
                         R"(
    using var a := new L(9L);
    using var b := new L(null);
    using var c := new Mid<string>("s");
    Console.WriteLine($"{a.r} {a.t} {b.r = null} {c.r} {c.t}");
)"),
                 "9 9 True s s\n");
}

// §5.1 at the clause's arguments: the formal's type is the instantiation's.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, clause_argument_conversions) {
    expectOutput(program(R"(module M;
public class B<T>
  public u: T?;
  public constructor(x: T?) u := x; end constructor;
end B;
public class E(): B<double>(7)
end E;
public class F(): B<double>(null)
end F;
public class H: B<double>
  public constructor(k: int?) base(k); end constructor;
end H;
)",
                         R"(
    using var e := new E();
    using var f := new F();
    using var h := new H(5);
    Console.WriteLine($"{e.u} {f.u = null} {h.u}");
)"),
                 "7 True 5\n");
}

// The same for a base that is not generic. Pre-fix: `-56 -294967296`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, clause_unsigned_widening) {
    expectOutput(program(R"(module M;
public class B
  public u: long;
  public constructor(x: long) u := x; end constructor;
end B;
public class E(k: byte): B(k)
end E;
public class F(k: uint): B(k)
end F;
)",
                         R"(
    using var e := new E(200);
    using var f := new F(4000000000u);
    Console.WriteLine($"{e.u} {f.u}");
)"),
                 "200 4000000000\n");
}

// §22.5: an omitted argument takes its default at the instantiation.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, omitted_arguments) {
    expectOutput(program(R"(module M;
public class R<T>
  public item: T;
  public k: long;
  public constructor(v: T := default(T), k: long := 7)
    item := v; this.k := k;
  end constructor;
end R;
public class A: R<long>
end A;
public class B(): R<long>(5000000000L)
end B;
public class E: R<double>
  public constructor() base(k := 3); end constructor;
end E;
)",
                         R"(
    using var a := new A();
    using var b := new B();
    using var e := new E();
    Console.WriteLine($"{a.item} {a.k} {b.item} {b.k} {e.item} {e.k}");
)"),
                 "0 7 5000000000 7 0 3\n");
}

// §22.8 steps 0 and 2 of a base whose primary parameters all have defaults and
// which declares another constructor besides. Pre-fix: `0`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           implicit_base_runs_primary_field_initializers) {
    expectOutput(program(R"(module M;
public class B(n: int := 4)
  public x: int := n;
  public constructor(a: string, c: string) this(9); end constructor;
end B;
public class D: B
end D;
)",
                         R"(
    using var d := new D();
    Console.WriteLine(d.x);
)"),
                 "4\n");
}

// A fresh string argument is released once. Pre-fix: IR verification failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, string_argument_loop) {
    expectOutput(loopedProgram(kRoot + R"(
public class A(q: string): Root<string>(q + "!")
end A;
public class B<U>(q: U): Root<U>(q)
end B;
)",
                               R"(
      using var a := new A("abc" + i.ToString());
      using var b := new B<string>("abc" + i.ToString());
      n := n + a.item.Length - b.item.Length;
)"),
                 "200\n");
}

// §22.9: the constructor of a generic base throws inside a derived class's
// compiled constructor. Pre-fix: both freed the object (double free).
BEZEL_TEST(codegen_generic_base_ctor_call_3524, throwing_base_frees_once) {
    expectOutput(loopedProgram(R"(module M;
public class R<T>
  public item: T;
  public constructor(v: T)
    item := v;
    if Fails() then throw new Exception("boom"); end if;
  end constructor;
  public static method Fails(): bool => true;
end R;
public class D: R<string>
  public constructor(v: string) base(v); end constructor;
end D;
)",
                               R"(
      try
        using var d := new D("abc" + i.ToString());
        n := n + 1000;
      catch
        Exception => do
          n := n + 1;
        end
      end try;
)"),
                 "200\n");
}

// §27.5: the capture cell of a lambda argument is freed after the call.
// Pre-fix: one leaked cell for each `new`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, lambda_argument_loop) {
    expectOutput(loopedProgram(R"(module M;
public class R<T>
  public n: int;
  public constructor(g: () -> T) var q := g(); n := 3; end constructor;
end R;
public class D: R<string>
  public constructor(v: string) base(lambda() => v); end constructor;
end D;
)",
                               R"(
      using var d := new D("abc" + i.ToString());
      n := n + d.n;
)"),
                 "600\n");
}

// #2289, second program: `pad` and `wrote` of the base are filled at the
// base's instantiation. Pre-fix: heap-buffer-overflow.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, inherited_fields_2289) {
    expectOutput(program(R"(module M;
public class G2<T>(p: T)
  public pad: T := p;
  public wrote: int := 0;
  public virtual method Bump(n: int)
    wrote += n;
  end Bump;
end G2;
public class N2<T>(q: T): G2<T>(q)
  public override method Bump(n: int)
    wrote += n * 10;
  end Bump;
end N2;
)",
                         R"(
    var total := 0;
    for var i in 1 .. 200 do
      using var b := new N2<bool>(false);
      b.pad := true;
      b.Bump(3);
      total += b.wrote;
    end for;
    Console.WriteLine(total);
)"),
                 "6000\n");
}

const std::string kTwoChain = R"(module M;
public record Two<T>(X: T, Y: T);
public class A<T>
  public x: T;
  public tail: int := 7;
  public constructor(a: T) x := a; end constructor;
end A;
public class B<T>(a: T): A<T>(a)
  public bt: T := a;
end B;
public class D<K>: B<Two<K>>
  public constructor(p: K, q: K) base(new Two<K>(p, q)); end constructor;
end D;
)";

// The clause argument `a` of `B` is a field of `B<Two<long>>`. A receiver
// typed from `D<long>` substitutes `Two<K>` twice: the field is read past the
// end of the object. Pre-fix: IR verification failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, nested_argument_through_clause) {
    expectOutput(program(kTwoChain,
                         R"(
    using var d := new D<long>(5000000000L, 6L);
    Console.WriteLine($"{d.x.X} {d.x.Y} {d.bt.X} {d.bt.Y} {d.tail}");
)"),
                 "5000000000 6 5000000000 6 7\n");
}

// The same clause with permuted parameter names. Pre-fix: IR verification
// failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, permuted_names_through_clause) {
    expectOutput(program(R"(module M;
public class A<X, Y>
  public x: X;
  public y: Y;
  public tail: int := 7;
  public constructor(a: X, b: Y) x := a; y := b; end constructor;
end A;
public class B<Y, X>(a: Y, b: X): A<Y, X>(a, b)
end B;
public class D<X, Y>: B<X, Y>
  public constructor(p: X, q: Y) base(p, q); end constructor;
end D;
)",
                         R"(
    using var d := new D<int, long>(5, 5000000000L);
    Console.WriteLine($"{d.x} {d.y} {d.tail}");
)"),
                 "5 5000000000 7\n");
}

// `new D<Two<T>>` in a method of `H<T>`: the `T` in the argument is `H`'s.
// Pre-fix: IR verification failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, new_with_open_nested_argument) {
    expectOutput(program(kTwoChain + R"(public class H<T>
  public method Make(p: T): owned D<Two<T>> =>
    new D<Two<T>>(new Two<T>(p, p), new Two<T>(p, p));
end H;
)",
                         R"(
    using var h := new H<long>();
    using var d := h.Make(5000000000L);
    Console.WriteLine($"{d.x.X.Y} {d.x.Y.X} {d.tail}");
)"),
                 "5000000000 5000000000 7\n");
}

// A property used as a function value inside an inlined constructor leaves
// the constructor's type bindings alone. Pre-fix: IR verification failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, property_reference_keeps_bindings) {
    expectOutput(program(kRoot + R"(
public class P<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
  public property Value: T => v;
end P;
public class D<T>(x: T): Root<T>(x)
end D;
public class F<T>
  public k: T;
  public constructor(a: T, h: P<byte>)
    var f: () -> byte := h.Value;
    k := a;
    using var d := new D<T>(a);
    Console.Write($"{f()} {d.item} {d.tag} ");
  end constructor;
end F;
)",
                         R"(
    using var h := new P<byte>(9);
    using var r := new F<long>(5000000000L, h);
    Console.WriteLine($"{r.k}");
)"),
                 "9 5000000000 7 5000000000\n");
}

// `this(...)` in `D<T>` over `B<string>`, whose parameter is `T` too. The
// arguments of `B` stayed active in the field initializer `F := x`. Pre-fix:
// heap-buffer-overflow; with another parameter name in `B` it was right.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, this_chain_same_parameter_name) {
    expectOutput(program(R"(module M;
public class B<T>(n: int := 5)
  public method N(): int => n;
end B;
public class D<T>(x: T): B<string>
  public f: T := x;
  public constructor(a: T, b: int) this(a); end constructor;
end D;
)",
                         R"(
    using var d := new D<int>(41, 2);
    using var e := new D<bool>(true, 2);
    Console.WriteLine($"{d.f} {d.N()} {e.f} {e.N()}");
)"),
                 "41 5 True 5\n");
}

// §22.7: "A static constructor runs once before the type's first use", and
// §22.12: "Each distinct instantiation has its own static state". Pre-fix the
// static constructor ran for the erased template alone: `0 1 2 0 1`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           static_constructor_runs_for_each_instantiation) {
    expectOutput(program(R"(module M;
public class B<T>
  public static c: int := 0;
  static constructor() c := 100; end constructor;
  public it: T;
  public seq: int;
  public constructor(v: T) it := v; seq := c; c := c + 1; end constructor;
  public method Count(): int => c;
end B;
)",
                         R"(
    using var a := new B<long>(5000000000L);
    using var b := new B<long>(6L);
    using var s := new B<string>("s");
    Console.WriteLine($"{a.seq} {b.seq} {b.Count()} {s.seq} {s.Count()}");
)"),
                 "100 101 102 100 101\n");
}

// §22.16: "an unproven `requires` clause is compiled as a runtime check in
// every build mode". Pre-fix a body lowered in place had no check:
// `0 3 0 4`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, requires_clause_is_checked) {
    expectOutput(R"(module M;
import System;
public class B<T>
  public n: int;
  public constructor(k: int) requires(k > 0) n := k; end constructor;
end B;
public class D<K>: B<K>
  public constructor(k: int) base(k); end constructor;
end D;
public class C
  public static method Try(z: int, viaBase: bool): string
    try
      if viaBase then
        using var d := new D<long>(z);
        return $"{d.n}";
      end if;
      using var b := new B<long>(z);
      return $"{b.n}";
    catch
      ContractViolationException => do
        return "violation";
      end
    end try;
  end Try;
  public static method Main(): int
    Console.WriteLine($"{Try(0, false)} {Try(3, false)} {Try(0, true)} {Try(4, true)}");
    return 0;
  end Main;
end C;
)",
                 "violation 3 violation 4\n");
}

// §28.3: an `owned` parameter that the constructor does not store is
// disposed when the constructor ends. Pre-fix a body lowered in place never
// disposed it: `200 0` and a leak.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           owned_parameter_not_stored_is_disposed) {
    expectOutput(R"(module M;
public class St
  public static dis: int := 0;
end St;
public class Cell
  public t: int;
  public constructor(k: int) t := k; end constructor;
  destructor St.dis := St.dis + 1; end destructor;
end Cell;
public class B<T>
  public v: T;
  public constructor(v0: T, owned c: Cell) v := v0; end constructor;
end B;
public class D<K>(v0: K, k: int): B<K>(v0, new Cell(k))
end D;
public class C
  public static method Main(): int
    var n := 0;
    for var i in 1 .. 200 do
      using var b := new B<long>(5000000000L, new Cell(i));
      using var d := new D<string>("s", i);
      n := n + d.v.Length;
    end for;
    Console.WriteLine($"{n} {St.dis}");
    return 0;
  end Main;
end C;
)",
                 "200 400\n");
}

// Control, green before the fix. A constructor of `B<int>` builds an object
// of `C2<int>`, whose base is `B<long>`. A fix that lowers the body of
// `B<int>`'s constructor in place and marks the active bindings as those of
// the class under construction lays out `C2<int>`'s base part as `B<int>`:
// heap-buffer-overflow (the second refused fix, 74fea0f68).
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           control_derived_instance_built_in_base_constructor) {
    expectOutput(program(R"(module M;
public class B<T>
  public x: T;
  public tail: int := 7;
  public constructor(a: T) x := a; end constructor;
  public constructor(a: T, k: int)
    x := a;
    using var c := new C2<T>(a);
    Console.WriteLine($"{c.x} {c.tail} {c.cl} {c.own}");
  end constructor;
end B;
public class C2<T>: B<long>
  public cl: int := 9;
  public own: T;
  public constructor(p: T) base(5000000000L); own := p; end constructor;
end C2;
)",
                         R"(
    using var b := new B<int>(5, 1);
)"),
                 "5000000000 7 9 5\n");
}

// Control, green before the fix: there the erased template ran, and the
// static constructor ran for the erased template only. A fix that lowers
// this body at the instantiation without running the instantiation's static
// constructor prints `0 1` (§22.7; the first refused fix, 85da5e932).
BEZEL_TEST(codegen_generic_base_ctor_call_3524, control_static_ctor_of_base) {
    expectOutput(program(R"(module M;
public class B<T>
  public static c: int := 0;
  static constructor() c := 100; end constructor;
  public it: T;
  public seq: int;
  public constructor(v: T) it := v; seq := c; c := c + 1; end constructor;
end B;
public class D(v: int): B<int>(v)
end D;
)",
                         R"(
    using var a := new D(1);
    using var b := new D(1);
    Console.WriteLine($"{a.seq} {b.seq}");
)"),
                 "100 101\n");
}

// §22.7, §22.12, §23.1: a class with a static auto-property and a static
// constructor. Each instantiation has its own static state, the property's
// cell included, and runs the static constructor before its first use.
// MEASURED: 828a0a352 printed `9 0 0 15 15 15` (only the erased template
// ran the static constructor, on cells no instantiation read), a055f45dd
// `0 0 0 15 15 15`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           static_auto_property_with_static_constructor) {
    expectOutput(program(R"(module M;
public class G<T>
  public static property P: int := 5;
  public static c: int := 0;
  public m: int;
  static constructor() c := 9; P := P + 10; end constructor;
  public constructor() m := c; end constructor;
  public method C(): int => c;
end G;
public class D: G<long>
  public z: int := 1;
end D;
)",
                         R"(
    using var d := new D();
    using var g := new G<string>();
    Console.WriteLine($"{d.m} {g.m} {g.C()} {G<long>.P} {G<string>.P} {G<int>.P}");
)"),
                 "9 9 9 15 15 15\n");
}

// §28.4, §14.1: an owned field of a class in the middle of a chain whose base
// clause composes its argument (`Mid<Two<T>>`). The disposer of the base
// subobject runs at the instantiation the clause names. MEASURED on
// 828a0a352: IR verification failure; with the `int` object alone a wrong
// `fB0` and the field never disposed. a055f45dd laid the object out right
// and its disposer read past it (AddressSanitizer).
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           owned_field_under_a_composed_base_argument) {
    expectOutput(program(R"(module M;
public class St
  public static dis: int := 0;
end St;
public class Cell
  public t: int;
  public constructor(k: int) t := k; end constructor;
  destructor St.dis := St.dis + 1; end destructor;
end Cell;
public record Two<T>(X: T, Y: T);
public class B<T>
  public fB0: T;
  public constructor(a0: T, n: int) fB0 := a0; end constructor;
end B;
public class Mid<T>(a0: T, n: int): B<T>(a0, n)
  public owned zC: Cell := new Cell(4);
end Mid;
public class D<T>(a0: T, n: int): Mid<Two<T>>(new Two<T>(a0, a0), n)
end D;
public class Run
  public static method Go(i: int)
    using var d := new D<int>(5, i);
    using var e := new D<string>("s", i);
    if d.zC.t <> 4 or e.zC.t <> 4 or d.fB0.Y <> 5 or e.fB0.X <> "s" then
      Console.WriteLine("BAD");
    end if;
  end Go;
end Run;
)",
                         R"(
    for var i in 0..<50 do Run.Go(i); end for;
    Console.WriteLine($"{St.dis} end");
)"),
                 "100 end\n");
}

// #7348 (§22.7, §22.13): the issue's program. Reading `G<string>.S` is a first
// use of `G<string>`, whose static constructor runs before it, once for
// each instantiation. MEASURED on 828a0a352: `0 0 0`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           static_constructor_before_first_static_read_7348) {
    expectOutput(program(R"(module M;
public class G<T>
  public static S: int := 0;
  static constructor() S := S + 1; end constructor;
end G;
)",
                         R"(
    var a := G<string>.S;
    var b := G<int>.S;
    Console.WriteLine($"{a} {b} {G<string>.S}");
)"),
                 "1 1 1\n");
}

// §22.12: "Each distinct instantiation has its own static state", and a name
// found through a derived class is the declaring type's member "at the
// substitution the base clause supplies". The constructor of `G<long>` and
// every reader count in ONE cell: a bare name in the derived class, the
// qualified name, a generic derived class. MEASURED on r49-batch27p:
// `3 3 0 3 0` (the erased constructor counted every instantiation in the
// template's cell, which the qualified name does not read); a7bfb00f1, the
// fourth design as first handed back, printed `0 0 2 0 1` (the constructor
// moved to the instantiation's cell and the bare name stayed on the
// template's).
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           derived_class_reads_inherited_static_by_bare_name) {
    expectOutput(program(R"(module M;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
end G;
public class D: G<long>
  public z: int := 1;
  public method I(): int => c;
  public static method S(): int => c;
end D;
public class E<K>: G<K>
  public method I(): int => c;
end E;
)",
                         R"(
    using var p := new D();
    using var q := new D();
    using var e := new E<string>();
    Console.WriteLine($"{q.I()} {D.S()} {G<long>.c} {e.I()} {G<string>.c}");
)"),
                 "2 2 2 1 1\n");
}

// The same for the derived class's own constructor and destructor (§22.7,
// §37.2): both name `c` through `D`, so both use the cell of `G<long>`.
// MEASURED on r49-batch27p: `1 0` then `0`; a7bfb00f1: `0 1` then `1`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           derived_constructor_and_destructor_use_the_instantiation_cell) {
    expectOutput(program(R"(module M;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public method M(): int => c;
end G;
public class D: G<long>
  public at: int;
  public constructor() at := c; end constructor;
  destructor c := c + 100; end destructor;
end D;
)",
                         R"(
    do
      using var a := new D();
      Console.WriteLine($"{a.at} {a.M()}");
    end;
    Console.WriteLine(G<long>.c);
)"),
                 "1 1\n101\n");
}

// §14.1, §22.12: every way of reaching a member of `G<long>` through `D`
// runs the body of the instantiation: the Object slots (§8.3, §8.5), a method
// reference (§27.6), a static property's accessors (§23.3), a default
// argument (§22.5), an operator (§25.1). MEASURED on r49-batch27p: the second
// line `7 7 0 0` (the setter wrote the template's cell); a7bfb00f1: first
// line `c0 0 0 0 0 0` (each of them ran the erased template body, which
// reads the cell the constructor no longer writes).
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           every_reader_of_a_static_runs_at_the_instantiation) {
    expectOutput(program(R"(module M;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public method M(): int => c;
  public static method Sg(): int => c;
  public static property Cnt: int
    get => c;
    set => do c := value; end;
  end Cnt;
  public method Df(k: int := c): int => k;
  public override method ToString(): string => $"c{c}";
  public override method Equals(o: Object?): bool => c = 2;
  public override method GetHashCode(): int => c;
  public static method operator +(a: G<T>, b: G<T>): int => c;
end G;
public class D: G<long>
  public z: int := 1;
end D;
)",
                         R"(
    using var p := new D();
    using var q := new D();
    var o: Object := q;
    var f: () -> int := q.M;
    var g: () -> int := D.Sg;
    Console.WriteLine($"{o.ToString()} {o.GetHashCode()} {f()} {g()} {q.Df()} {p + q}");
    D.Cnt := 7;
    Console.WriteLine($"{G<long>.Cnt} {D.Cnt} {q.M()} {G<long>.c}");
)"),
                 "c2 2 2 2 2 2\n7 7 7 7\n");
}

// The same in every piece of the derived class's own code and through every
// spelling of the receiver: a static initializer, the static constructor, a
// field initializer and the destructor of `D` call the inherited static
// `Add` by its bare name; `IP := ...` and `this[0] := ...` run inherited
// accessors on the implicit receiver; `n?.Bump()` and `n?.M()` reach
// inherited methods through `?.` (§7.5). All of them run at `G<long>`
// (§14.1) and count in its one cell (§22.12). MEASURED on r49-batch27p:
// `1000 3011 106 106 0` then `0`; a7bfb00f1: `1000 3010 107 107 1` then
// `1`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           code_of_a_derived_class_runs_inherited_members_at_the_instantiation) {
    expectOutput(program(R"(module M;
public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public method M(): int => c;
  public method Bump() c := c + 100; end Bump;
  public static method Add(k: int): int c := c + k; return c; end Add;
  public property IP: int
    get => c;
    set => do c := value; end;
  end IP;
  public property [i: int]: int
    get => c + i;
    set => do c := c + value; end;
  end;
end G;
public class D: G<long>
  public static s: int := Add(1000);
  public f: int := Add(10);
  static constructor() Add(2000); end constructor;
  public method W() IP := IP + 1; this[0] := 5; end W;
  destructor Add(100000); end destructor;
  public method I(): int => c;
end D;
)",
                         R"(
    do
      using var a := new D();
      a.W();
      var n: D? := a;
      n?.Bump();
      Console.WriteLine($"{D.s} {a.f} {n?.M()} {a.I()} {G<long>.c}");
    end;
    Console.WriteLine(G<long>.c);
)"),
                 "1000 3011 3117 3117 3117\n103117\n");
}

// F5-A of the fifth review. §12.3: `base.M()` runs the base class's member,
// and per §14.1 the base class of `D` is `G<long>`, whose statics are its own
// (§22.12). `base.ToString()` ran the erased template of `G`, which reads
// the template's cell. MEASURED on r30-c1 6d7a65df5: `g0d`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, base_tostring_runs_the_body_of_the_instantiation) {
    expectOutput(R"(module M;
import System;
import System.Collections.Generic;
public class G<T>
  public static c: int := 0;
  public constructor(k: int) c := c + k; end constructor;
  public override method ToString(): string => $"g{c}";
end G;
public class D: G<long>
  public constructor() base(1); end constructor;
  public override method ToString(): string => base.ToString() + "d";
end D;
public class Program
  public static method Main(): int
    using var p := new D(); using var q := new D();
    Console.WriteLine(q.ToString());
    return 0;
  end Main;
end Program;
)",
                 "g2d\n");
}

// F5-B. §27.6: a method reference calls what the call `q.Vt(x)` calls. The
// vtable slot of `Vt(x: T)` holds the erased template (its signature moves
// with `T`), so the reference makes the call the way the direct call does.
// MEASURED on r30-c1 6d7a65df5: `0 2`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, reference_to_a_virtual_method_whose_signature_names_t) {
    expectOutput(R"(module M;
import System;
import System.Collections.Generic;
public class G<T>
  public static c: int := 0;
  public constructor(k: int) c := c + k; end constructor;
  public virtual method Vt(x: T): int => c;
end G;
public class D: G<long>
  public constructor() base(1); end constructor;
end D;
public class Program
  public static method Main(): int
    using var p := new D(); using var q := new D();
    var f: (long) -> int := q.Vt;
    Console.WriteLine($"{f(5L)} {q.Vt(5L)}");
    return 0;
  end Main;
end Program;
)",
                 "2 2\n");
}

// F5-C. `base.ToString()` and `base.Equals(o)` in `Mi<U>`, lowered for
// `Mi<int>`: the class whose body it is, and so the class whose base is
// meant, is `Mi` (§12.3), whatever function the body is lowered into.
// `G` declares no `Equals`, so `base.Equals(o)` is reference identity
// (§8.3). MEASURED on r30-c1 6d7a65df5: `g2m g2m False`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, base_call_in_a_generic_middle_class) {
    expectOutput(R"(module M;
import System;
import System.Collections.Generic;
public class G<T>
  public static c: int := 0;
  public constructor(k: int) c := c + k; end constructor;
  public override method ToString(): string => $"g{c}";
end G;
public class Mi<U>: G<U>
  public constructor() base(1); end constructor;
  public override method ToString(): string => base.ToString() + "m";
  public override method Equals(o: Object?): bool => base.Equals(o);
  public override method GetHashCode(): int => 1;
end Mi;
public class D: Mi<int> public z: int := 1; end D;
public class Program
  public static method Main(): int
    using var p := new D(); using var q := new D();
    var m: Mi<int> := q;
    Console.WriteLine($"{q.ToString()} {m.ToString()} {q.Equals(q)}");
    return 0;
  end Main;
end Program;
)",
                 "g2m g2m True\n");
}

// F5-D. §25.1: an operator of `G<T>` applied to operands of `D: G<long>`
// is `G<long>`'s (§14.1). `this` is such an operand. MEASURED on r30-c1
// 6d7a65df5: `0 0 0 0`.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, operator_on_this_in_a_derived_class) {
    expectOutput(R"(module M;
import System;
import System.Collections.Generic;
public class G<T>
  public static c: int := 0;
  public constructor(k: int) c := c + k; end constructor;
  public static method operator *(a: G<T>, k: int): int => c * k;
  public static method operator +(a: G<T>, b: G<T>): int => c;
  public static method operator -(a: G<T>): int => -c;
end G;
public class D: G<long>
  public constructor() base(1); end constructor;
  public method Oo(o: D): string => $"{this * 10} {this + this} {-this} {o + this}";
end D;
public class Program
  public static method Main(): int
    using var p := new D(); using var q := new D();
    Console.WriteLine(q.Oo(p));
    return 0;
  end Main;
end Program;
)",
                 "20 2 -2 2\n");
}

// F5-G. §7.5: `h?.M()` performs the access `h.M()` performs and yields null
// for a null receiver; a result that is nullable already (`T` is `long?`) is
// not lifted again. MEASURED on r30-c1 6d7a65df5: IR verification failure.
BEZEL_TEST(codegen_generic_base_ctor_call_3524, null_conditional_call_at_a_nullable_type_argument) {
    expectOutput(R"(module M;
import System;
import System.Collections.Generic;
public class Holder<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method Get(): T => _v;
  public method IdB(x: T): T => x;
end Holder;
public class Program
  public static method Main(): int
    var a: long? := 5000000000L; var n: long? := null; var i: int? := 7; var s: string? := "s";
    var h: Holder<long?>? := new Holder<long?>(a);
    var hn: Holder<long?>? := new Holder<long?>(n);
    var hi: Holder<int?>? := new Holder<int?>(i);
    var hs: Holder<string?>? := new Holder<string?>(s);
    Console.WriteLine($"{h?.Get() ?? -1L} {hn?.Get() is null} {hi?.IdB(i) ?? -1} {hs?.Get() ?? "nil"}");
    return 0;
  end Main;
end Program;
)",
                 "5000000000 True 7 s\n");
}

// §27.6 / §14.1 (v0.376): a method reference formed in a generic body over a
// receiver `Cell<T>` / `Pt<T>` calls the member at the instantiation the body
// runs at. Red without the substituted key in `makeGenericReceiverMRefThunk`:
// the erased template formed the thunk first, under the name `T`, and the
// instantiation's constructor took it (`g()` printed 0 for the long and
// crashed for the string; right on origin/main 3450bd592, where one
// instantiation gave the constructor its type).
BEZEL_TEST(codegen_generic_base_ctor_call_3524, method_reference_over_a_generic_receiver_in_a_generic_body) {
    expectOutput(R"(module M;
import System;
public record Pt<V>(V: V, K: int) public method Key(): int => K; end Pt;
public class Cell<V>
  private _v: V;
  public constructor(v: V) _v := v; end constructor;
  public method Get(): V => _v;
end Cell;
public class G<T>
  public r: string;
  public constructor(x: T)
    using var c := new Cell<T>(x); var g: () -> T := c.Get;
    var p := new Pt<T>(x, 3); var k: () -> int := p.Key;
    r := $"{g()} {k()}";
  end constructor;
  public method Go(x: T): string
    using var c := new Cell<T>(x); var g: () -> T := c.Get;
    return $"{g()}";
  end Go;
end G;
public class DL: G<long> public constructor(x: long) base(x); end constructor; end DL;
public class DS: G<string> public constructor(x: string) base(x); end constructor; end DS;
public class Program
  public static method Main(): int
    using var a := new DL(5000000000L); using var b := new DS("s" + 1.ToString());
    Console.WriteLine($"{a.r} {b.r} {a.Go(6000000000L)} {b.Go("t")}");
    return 0;
  end Main;
end Program;
)",
                 "5000000000 3 s1 3 6000000000 t\n");
}

// §22.10, §37.6: what an argument of the clause leaves to dispose belongs to
// the constructor of the derived instantiation. A generic base at a type wider
// than an int, reached from a generic class: IR verification failure on
// 828a0a352; with the clause lowered outside any scope, two leaks per object.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           clause_argument_temporary_is_released) {
    expectOutput(loopedProgram(R"(module M;
public class B<T>
  public n: int;
  public constructor(x: T, f: () -> int) n := f(); end constructor;
end B;
public class G<T>(s: string): B<string>(s, lambda(): int => s.Length) end G;
)",
                               R"(    using var a := new G<long>("ab" + i.ToString());
    if a.n > 2 then n := n + 1; end if;
)"),
                 "200\n");
}

// §27.5: a cell that an argument of `base(...)` or `this(...)` makes for a
// parameter lives as long as the parameter, which the body still names, and
// §37.6: the argument's closure is released before it. Without that: a
// heap-use-after-free, in a class that is not generic on 828a0a352 too.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           parameter_captured_in_a_chain_argument_outlives_the_chain) {
    expectOutput(loopedProgram(R"(module M;
public class H
  public static method Ap(f: () -> int): int => f();
end H;
public class B<T>
  public n: int;
  public constructor(x: T, k: int) n := k; end constructor;
end B;
public class G<T>: B<T>
  public constructor(x: T, s: string)
    base(x, H.Ap(lambda(): int => s.Length));
    n := n + s.Length;
  end constructor;
  public constructor(x: T, s: string, d: int)
    this(x, s, H.Ap(lambda(): int => s.Length) + d, true);
    n := n + s.Length;
  end constructor;
  public constructor(x: T, s: string, d: int, e: bool)
    base(x, s.Length + d + H.Ap(lambda(): int => s.Length));
  end constructor;
end G;
public class P
  public n: int;
  public constructor(k: int) n := k; end constructor;
end P;
public class Q: P
  public constructor(s: string)
    base(H.Ap(lambda(): int => s.Length));
    n := n + s.Length;
  end constructor;
end Q;
public class E<T>
  public n: int;
  public constructor(f: () -> int) n := f(); end constructor;
end E;
public class F<T>: E<T>
  public constructor(s: string)
    base(lambda(): int => s.Length);
    n := n + s.Length;
  end constructor;
end F;
)",
                               R"(    using var e := new F<long>("ab"); n := n + e.n;
    using var a := new G<long>(1L, "abc");
    using var b := new G<string>("x", "abc", 1);
    using var c := new Q("abcd");
    n := n + a.n * 10000 + b.n * 100 + c.n;
)"),
                 "12262400\n");
}

// §12.8, §22.5: a base call that is not written fills the defaults of the
// base's constructor before the body has a scope. Without a scope of its own:
// the default's closure leaks for each object.
BEZEL_TEST(codegen_generic_base_ctor_call_3524,
           default_argument_of_an_implicit_base_call_is_released) {
    expectOutput(loopedProgram(R"(module M;
public class B<T>
  public n: int;
  public constructor(f: () -> int := lambda(): int => 7) n := f(); end constructor;
end B;
public class G<T>: B<T>
  public constructor(x: T) n := n + 1; end constructor;
end G;
)",
                               R"(    using var a := new G<long>(1L);
    n := n + a.n;
)"),
                 "1600\n");
}
