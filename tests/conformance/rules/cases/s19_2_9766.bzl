//! case: s19_2_9766
//! doc: spec
//! section: 19.2
//! title: case joins of a local and a fresh lambda assigned back to the same local
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 733
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p03. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var g: () -> int := lambda() => 4;
      g := (case i mod 2 of 0 => g, _ => lambda() => 6);
      g := (case i mod 3 of 0 => lambda() => 1, _ => g);
      acc := acc + g();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
