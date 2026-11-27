//! case: s19_2_9765
//! doc: spec
//! section: 19.2
//! title: a case join of a field and a fresh lambda stored back into the same field
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 9393
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p02. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Holder
  public F: () -> int := lambda() => 40;
  public G: () -> int := lambda() => 30;
end Holder;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      h.F := (case i mod 2 of 0 => h.F, _ => lambda() => 8);
      h.G := (case i mod 3 of 0 => h.G, 1 => lambda() => 9, _ => h.G);
      acc := acc + h.F() + h.G();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
