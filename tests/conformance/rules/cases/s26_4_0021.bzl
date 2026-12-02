//! case: s26_4_0021
//! doc: spec
//! section: 26.4
//! title: non-generic and identity-head extensions still bind each receiver argument by position
//! rule: multiple parameters are permitted (`extension Dictionary<K, V>`), and each binds a distinct name
//! cites: 26.5
//! expect: run
//! output: 42
//!   hello
//!   4
//!   7
//!   z
//! notes: Harvested from rev-c59 (#10151): admitting control, same verdict on the pre-fix arm.
module Conf;
// trace: Plain.Dbl = 21*2 = 42. Identity head Pair<K,V>: K := first argument, V := second. p: Bb = b = hello, Aa = a = 4. q: Bb = 7, Aa = z.
class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

class Plain
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Plain;

extension Plain
  public method Dbl(): int => this.n * 2;
end;

extension Pair<K, V>
  public method Bb(): V => this.b;
  public method Aa(): K => this.a;
end;

class C
  public static method Main(): int
    using var p := new Pair<int, string>(4, "hello");
    using var q := new Pair<string, long>("z", 7L);
    using var pl := new Plain(21);
    Console.WriteLine(pl.Dbl());
    Console.WriteLine(p.Bb());
    Console.WriteLine(p.Aa());
    Console.WriteLine(q.Bb());
    Console.WriteLine(q.Aa());
    return 0;
  end Main;
end C;
