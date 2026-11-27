//! case: s19_2_9762
//! doc: spec
//! section: 19.2
//! title: a case join nested in a mixed if expression survives its source array being cleared
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 1764
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p07. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr := new Array<() -> int>();
      arr.Add(lambda() => 2);
      var f: () -> int := lambda() => 5;
      var g := (if i mod 5 = 0 then (case i mod 3 of 0 => arr[0], _ => lambda() => 4) else f);
      var k := (if i mod 2 = 0 then f else (case i mod 3 of 0 => lambda() => 6, _ => arr[0]));
      arr.Clear();
      acc := acc + g() + k();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
