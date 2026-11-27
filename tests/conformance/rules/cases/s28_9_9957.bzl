//! case: s28_9_9957
//! doc: spec
//! section: 28.9
//! title: a function-typed local chosen by an if-expression, then reassigned and called, 200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 28.3, 27.5
//! expect: run
//! stdout: 21534
//! notes: Harvested from the #9370 review (r43-rev-m207-9370-ff1, probe q03). d is initialised from one
//!   of two outer closures by an if-expression and, on even iterations, reassigned to a new closure,
//!   then called. The totals: even i gives 10, odd i gives 4 when i is a multiple of 3 and 6 otherwise,
//!   plus the owned h's field call 100 per iteration. Evens: 100 * 10 = 1000; odds: 33 * 4 + 67 * 6 =
//!   534; fields: 20000; total 21534.
module Conf;

public class Hx
  public F: (int) -> int;
  public G: (int) -> int;

  public constructor()
    F := lambda(x: int): int => x + 100;
    G := lambda(x: int): int => x + 200;
  end constructor;
end Hx;

public class Program
  public static method Main()
    var t := 0;
    var g: (int) -> int := lambda(x: int): int => x - 1;
    var g2: (int) -> int := lambda(x: int): int => x + 1;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var d: (int) -> int := (if i mod 3 = 0 then g else g2);
      if i mod 2 = 0 then d := lambda(x: int): int => x * 2; end if;
      t := t + d(5);
      t := t + h.F(0);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
