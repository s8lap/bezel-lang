//! case: s28_3_9931
//! doc: spec
//! section: 28.3
//! title: a ?? join of two borrows captured by two closures: a late read sees the reassigned value
//! rule: borrowed ⊓ borrowed = **borrowed** with the union of sources
//! cites: 28.3.4, 28.9, 27.5
//! expect: run
//! stdout: 141200
//! notes: Harvested from the #9529 review (r43-rev-m225-9529-ff1, probe probes/z_A0_p2.bzl). Loop of
//!   200 over a using-var host; a wrongly freed join cell would read freed memory. Shape: two capturing
//!   lambdas.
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
    var d := hn?.F ?? h.F;
    var k := lambda(x: int): int => d(x);
    d := h.G;
    return k;
  end BuildK;
  public static method BuildD(h: Hx, hn: Hx?, hm: Hx?, i: int): (int) -> int
    var d := hn?.F ?? h.F;
    var k := lambda(x: int): int => d(x);
    var t := k(1);
    d := h.G;
    return d;
  end BuildD;
  public static method Body(h: Hx, hn: Hx?, hm: Hx?, i: int): int
    var d := hn?.F ?? h.F;
    var k1 := lambda(x: int): int => d(x);
    var k2 := lambda(x: int): int => d(x) + 1;
    var t := k1(1) + k2(1);
    d := h.G;
    t := t + d(1) + k1(2) + h.F(0);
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
