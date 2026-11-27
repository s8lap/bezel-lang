//! case: s28_9_9956
//! doc: spec
//! section: 28.9
//! title: a coalesce of a nullable function parameter and an owned receiver's field function, captured,
//!   200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 28.3, 27.5
//! expect: run
//! stdout: 40400
//! notes: Harvested from the #9370 review (r43-rev-m207-9370-ff1, probe p12). Run takes a nullable
//!   function value p and the receiver h, binds d := p ?? h.F and captures d in a closure called once.
//!   With a non-null p the alias is p, which is h.F itself, and with null it is the field read; both
//!   give h.F(1) = 101. The two calls per iteration give 202: 40400 over 200 iterations.
module Conf;

public class Hx
  public F: (int) -> int;

  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Hx;

public class Program
  public static method Run(p: ((int) -> int)?, h: Hx): int
    var d := p ?? h.F;
    var k := lambda(x: int): int => d(x);
    return k(1);
  end Run;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var q: ((int) -> int)? := h.F;
      t := t + Run(q, h) + Run(null, h);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
