//! case: s27_7_1_5301
//! doc: spec
//! section: 27.7.1
//! title: method references compare equal exactly when they denote the same method and receiver
//! rule: A method reference equals another method reference iff both denote the
//!   same method and, for instance references, are bound to the same receiver
//! cites: 22.6
//! expect: run
//! output: 11111111
//!   12481248
//!   567567
//!   33
//!   0
//!   10010
//!   551005100
//! issue: 9883
//! notes: Spec 27.7.1: overloads are distinct methods (22.6); a static reference
//!   captures no receiver and equals every other reference to the same method,
//!   in the same module or another. Lines: eight same-overload equalities (1),
//!   the eight calls twice, six array calls, `ref` calls 3 and 3, cross-pair
//!   inequalities 0, bound-vs-static `10010`, calls 5,5,1005,100. Cross-module
//!   equalities print 0 on the older base.
//!   fix #10510 (§27.6, §28.3.8, v0.361): the helper that formed a BOUND
//!   reference in the imported module and returned it (`Inst.Mk(b)`) is gone —
//!   a bound reference over a class-typed receiver is capture-bearing (§27.6:
//!   "the instance is captured at formation — by reference for class- or
//!   interface-typed receivers"), so it may not be returned from the method
//!   that forms it (§28.3.8's sink rule). The bound pair is now formed in this
//!   module over the imported module's instance (`x1.M`), which is the same
//!   equality the rule states — "both denote the same method and, for instance
//!   references, are bound to the same receiver" — and the cross-module
//!   equality stays covered by the STATIC reference pair (`st = st2`).
module M;
import L;
class C
  public static method Main(): int
    var a := Util.A(); var b := Util.B(); var c := Util.C(); var d := Util.D();
    var e := Util.E(); var g := Util.G(); var h := Util.H(); var i := Util.I();
    var a2: (int) -> int := Util.F;
    var b2: (int?) -> int := Util.F;
    var c2: (ref int) -> int := Util.F;
    var d2: (string) -> int := Util.F;
    var e2: (Array<int>) -> int := Util.F;
    var g2: (Array<string>) -> int := Util.F;
    var h2: (Array<int>?) -> int := Util.F;
    var i2: (double) -> int := Util.F;
    var s := "";
    s += (if a = a2 then "1" else "0");
    s += (if b = b2 then "1" else "0");
    s += (if c = c2 then "1" else "0");
    s += (if d = d2 then "1" else "0");
    s += (if e = e2 then "1" else "0");
    s += (if g = g2 then "1" else "0");
    s += (if h = h2 then "1" else "0");
    s += (if i = i2 then "1" else "0");
    Console.WriteLine(s);
    Console.WriteLine(a(0).ToString() + b(null).ToString() + d("").ToString() + i(1.0).ToString() + a2(0).ToString() + b2(null).ToString() + d2("").ToString() + i2(1.0).ToString());
    var arrI := new Array<int>(1); var arrS := new Array<string>(1);
    Console.WriteLine(e(arrI).ToString() + g(arrS).ToString() + h(null).ToString() + e2(arrI).ToString() + g2(arrS).ToString() + h2(null).ToString());
    var cx := 0; var c2x := 0;
    Console.WriteLine(c(ref cx).ToString() + c2(ref c2x).ToString());
    // cross-pair inequality
    var neq := 0;
    if a = i2 then neq += 1; end if;
    if e = g2 then neq += 1; end if;
    if e = h2 then neq += 1; end if;
    if d = b2 then neq += 1; end if;
    Console.WriteLine(neq);
    // bound vs static vs distinct instance methods, same name in different class
    using var x1 := new Inst(5);
    using var x2 := new Inst(5);
    var m1: () -> int := x1.M; var m1b: () -> int := x1.M; var m2: () -> int := x2.M; var n1: () -> int := x1.N;
    var st := Inst.MkS(); var st2: () -> int := Inst.M2;
    Console.WriteLine((if m1 = m1b then "1" else "0") + (if m1 = m2 then "1" else "0") + (if m1 = n1 then "1" else "0") + (if st = st2 then "1" else "0") + (if st = m1 then "1" else "0"));
    Console.WriteLine(m1().ToString() + m2().ToString() + n1().ToString() + st().ToString());
    return 0;
  end Main;
end C;
