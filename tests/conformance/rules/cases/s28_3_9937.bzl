//! case: s28_3_9937
//! doc: spec
//! section: 28.3
//! title: a ?? join with a producer-call left operand and a borrow right keeps the producer value alive
//! rule: borrowed ⊓ borrowed = **borrowed** with the union of sources
//! cites: 28.3.4, 28.9, 27.5
//! expect: run
//! stdout: 62200
//! notes: Harvested from the #9529 review (r43-rev-m225-9529-ff1, probe old/r05_left_producer.bzl).
//!   Loop of 200 over a using-var host; a wrongly freed join cell would read freed memory. Admitting
//!   twin of the all-borrow joins: the left operand is a +1 producer, so the join is not an alias of
//!   borrows.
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
      var d := hn?.Maybe() ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1); d := h.G; t := t + d(1) + h.F(0);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
