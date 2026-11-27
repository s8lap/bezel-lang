//! case: s28_3_9939
//! doc: spec
//! section: 28.3
//! title: a ?? join with a producer left operand, captured and reassigned twice, read after both writes
//! rule: borrowed ⊓ borrowed = **borrowed** with the union of sources
//! cites: 28.3.4, 28.9, 27.5
//! expect: run
//! stdout: 62400
//! notes: Harvested from the #9529 review (r43-rev-m225-9529-ff1, probe
//!   old/u06_leftprod_cap_reassign_twice.bzl). Loop of 200 over a using-var host; a wrongly freed join
//!   cell would read freed memory. Admitting twin: a producer arm with two reassigns.
module Conf;
public class Hx
  public F: (int) -> int;
  public G: (int) -> int;
  public constructor() F := lambda(x: int): int => x + 100; G := lambda(x: int): int => x + 200; end constructor;
  public method GetF(): (int) -> int
    return F;
  end GetF;
  public method Make(): (int) -> int
    return lambda(x: int): int => x + 7;
  end Make;
  public method Maybe(): ((int) -> int)?
    return lambda(x: int): int => x + 9;
  end Maybe;
end Hx;
public class Program
  public static method Pick(g: ((int) -> int)?, f: (int) -> int): int
    var d := g ?? f;
    var k := lambda(x: int): int => d(x);
    var t := k(1);
    d := lambda(x: int): int => x + 50;
    t := t + d(1) + f(0);
    return t;
  end Pick;
  public static method Build(h: Hx): (int) -> int
    var hn: Hx? := h;
    var d := hn?.F ?? h.F;
    var k := lambda(x: int): int => d(x);
    d := h.G;
    return k;
  end Build;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := h;
      var d := hn?.Maybe() ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1); d := h.G; d := h.F; t := t + d(1) + k(1) + h.F(0);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
