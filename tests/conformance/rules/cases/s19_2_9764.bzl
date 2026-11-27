//! case: s19_2_9764
//! doc: spec
//! section: 19.2
//! title: case joins added to an array survive the source array being cleared
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 1531
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p01. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var src := new Array<() -> int>();
      src.Add(lambda() => 2);
      var f: () -> int := lambda() => 5;
      using var dst := new Array<() -> int>();
      dst.Add((case i mod 3 of 0 => f, 1 => src[0], _ => lambda() => 7));
      dst.Add((case i mod 2 of 0 => lambda() => 1, _ => f));
      src.Clear();
      acc := acc + dst[0]() + dst[1]();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
