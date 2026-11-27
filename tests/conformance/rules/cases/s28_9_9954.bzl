//! case: s28_9_9954
//! doc: spec
//! section: 28.9
//! title: a closure over a local aliasing a coalesced function value (nullable local, else a field),
//!   200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 28.3, 27.5
//! expect: run
//! stdout: 21600
//! notes: Harvested from the #9370 review (r43-rev-m207-9370-ff1, probe p03). d is o ?? h.F: the
//!   nullable local o holds a closure, so d aliases it, and the else operand names a function-typed
//!   field of the owned local h. A function-typed local or field carries no disposal obligation, so the
//!   closure k that captures d and the field read h.F(0) are plain uses. k(1) is 8 and h.F(0) is 100,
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
      var o: ((int) -> int)? := lambda(x: int): int => x + 7;
      var d := o ?? h.F;
      var k := lambda(x: int): int => d(x);
      t := t + k(1);
      t := t + h.F(0);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
