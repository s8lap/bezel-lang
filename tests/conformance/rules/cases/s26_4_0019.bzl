//! case: s26_4_0019
//! doc: spec
//! section: 26.4
//! title: a permuted head Pair<V, K> binds its block parameters by position through chained methods
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.5
//! expect: run
//! output: hello
//!   hello
//!   4
//!   9
//!   9
//!   w
//! notes: Harvested from rev-c59 (#10151); stdout names the wrong-slot read a position-blind bind would make. Rewritten without printing a type-parameter value inside the extension body.
module Conf;
// trace: Receiver Pair<int,string> matches head Pair<V,K> at positions: V := int (position 0), K := string (position 1). F(): K = this.b, the class's V slot = "hello". H() = this.F() = hello. G(): V = this.a = 4, J() = 4. For Pair<string,long>("w",9L): V := string, K := long; F() = b = 9, H() = 9, J() = G() = a = w.
class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

extension Pair<V, K>
  public method F(): K => this.b;
  public method G(): V => this.a;
  public method H(): K => this.F();

  public method J(): V
    var g := this.G();
    return g;
  end J;
end;

class C
  public static method Main(): int
    using var p := new Pair<int, string>(4, "hello");
    using var q := new Pair<string, long>("w", 9L);
    Console.WriteLine(p.F());
    Console.WriteLine(p.H());
    Console.WriteLine(p.J());
    Console.WriteLine(q.F());
    Console.WriteLine(q.H());
    Console.WriteLine(q.J());
    return 0;
  end Main;
end C;
