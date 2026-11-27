//! case: s28_9_9955
//! doc: spec
//! section: 28.9
//! title: a closure over a local aliasing a conditional of a local closure and field function values,
//!   200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 28.3, 27.5
//! expect: run
//! stdout: 21600
//! notes: Harvested from the #9370 review (r43-rev-m207-9370-ff1, probe p04). d is an if-expression
//!   whose arms are a local closure o and a coalesce over fields of the owned local h; the condition is
//!   always true, so d aliases o. A closure k captures d and is called, and the field h.F is read
//!   afterwards. Function-typed values carry no disposal obligation, so every read is valid: 8 + 100 =
//!   108 per iteration, 21600 in all.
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
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := h;
      var o := lambda(x: int): int => x + 7;
      var d := (if i >= 0 then o else (hn?.G ?? h.G));
      var k := lambda(x: int): int => d(x);
      t := t + k(1);
      t := t + h.F(0);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
