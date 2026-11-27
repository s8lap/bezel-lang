//! case: s19_2_9763
//! doc: spec
//! section: 19.2
//! title: a case join nested in the scrutinee and an arm of another case survives the array being
//!   cleared
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 968
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p28. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr := new Array<() -> int>();
      arr.Add(lambda() => 2);
      var f: () -> int := lambda() => 5;
      var g := (case (case i mod 2 of 0 => 1, _ => 2) of 1 => f, _ => (case i mod 3 of 0 => arr[0], _ => lambda() => 6));
      arr.Clear();
      acc := acc + g();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
