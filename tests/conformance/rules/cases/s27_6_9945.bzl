//! case: s27_6_9945
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a payload-free or mixed choice copies it
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! output: 42379
//! notes: Harvested from the #9363 review (r43-rev-m168-9363, p13_payloadless). Light (no payloads) and Mixed
//!   (one int payload) are copyable choices. Trace: Green.Const is 42; Mk(Amber) reads Code, 3; Num(9).K is
//!   7; Num(9).V is 9; so 42 * 1000 + 3 * 100 + 7 * 10 + 9 = 42379.
module Conf;

public choice Light Red, Green, Amber;
  public method Code(): int => (case this of Red => 1, Green => 2, Amber => 3);
  public method Const(): int => 42;
end Light;

public choice Mixed Num(v: int), None;
  public method K(): int => 7;
  public method V(): int => (case this of Num(v) => v, None => 0);
end Mixed;

public class Program
  private static method Mk(l: Light): () -> int
    var f: () -> int := l.Code;
    return f;
  end Mk;

  public static method Main()
    var l := Light.Green;
    var f: () -> int := l.Const;
    var g := Mk(Light.Amber);
    var m := Mixed.Num(9);
    var h: () -> int := m.K;
    var k: () -> int := m.V;
    Console.WriteLine(f() * 1000 + g() * 100 + h() * 10 + k());
  end Main;
end Program;
