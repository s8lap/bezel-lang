//! case: s19_2_9908
//! doc: spec
//! section: 19.2
//! title: a nested case expression of array elements captured by a lambda after the array is cleared
//! rule: the only form an expression-position `case` admits (where the whole `case` produces a
//!   value)
//! cites: 19.2, 27.5, 28.9
//! expect: run
//! stdout: 750
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q08_nested). A lambda
//!   captures a variable initialised from an expression-position `case` whose arms are
//!   function-typed values. i mod 4 = 0 selects arr[0] (3 after +1); every other i selects arr[1]
//!   (4): 50*3 + 150*4 = 750. The printed total (no crash) is the oracle.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (case i mod 2 of 0 => (case i mod 4 of 0 => arr[0], _ => arr[1]), _ => arr[1]);
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
