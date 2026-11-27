//! case: s28_3_9936
//! doc: spec
//! section: 28.3
//! title: a parenthesised ?? join feeding another ?? join of borrows, captured in a loop, no reassign
//!   inside
//! rule: borrowed ⊓ borrowed = **borrowed** with the union of sources
//! cites: 28.3.4, 28.9, 27.5
//! expect: run
//! stdout: 121400
//! notes: Harvested from the #9529 review (r43-rev-m225-9529-ff1, probe probes/z_G1_p9.bzl). Loop of
//!   200 over a using-var host; a wrongly freed join cell would read freed memory. Shape: nested join,
//!   reassign after the loop.
module Conf;
public class Hx
  public F: (int) -> int;
  public G: (int) -> int;
  public constructor() F := lambda(x: int): int => x + 100; G := lambda(x: int): int => x + 200; end constructor;
  public method Make(): (int) -> int
    return lambda(x: int): int => x + 7;
  end Make;
  public method Maybe(): ((int) -> int)?
    return lambda(x: int): int => x + 9;
  end Maybe;
end Hx;
public class Holder
  public K: (int) -> int;
  public constructor() K := lambda(x: int): int => x; end constructor;
end Holder;
public class Program
  public static method BuildK(h: Hx, hn: Hx?, hm: Hx?, i: int): (int) -> int
    var d := (hm?.F ?? h.F) ?? h.G;
    var k := lambda(x: int): int => d(x);
    d := h.G;
    return k;
  end BuildK;
  public static method BuildD(h: Hx, hn: Hx?, hm: Hx?, i: int): (int) -> int
    var d := (hm?.F ?? h.F) ?? h.G;
    var k := lambda(x: int): int => d(x);
    var t := k(1);
    d := h.G;
    return d;
  end BuildD;
  public static method Body(h: Hx, hn: Hx?, hm: Hx?, i: int): int
    var d := (hm?.F ?? h.F) ?? h.G;
    var t := 0;
    for var j in 0 ..< 3 do
      var k := lambda(x: int): int => d(x) + j;
      t := t + k(1);
    end for;
    d := h.G;
    t := t + d(1) + h.F(0);
    return t;
  end Body;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := h;
      var hm: Hx? := null;
      t := t + Program.Body(h, hn, hm, i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
