//! case: s19_4_9900
//! doc: spec
//! section: 19.4
//! title: a guarded case arm over function-typed elements, captured by a lambda
//! rule: The first arm whose pattern matches *and* whose guard is true is selected.
//! cites: 19.4, 19.2, 27.5
//! expect: run
//! stdout: 703
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q10_guard). A lambda
//!   captures a variable initialised from an expression-position `case` whose arms are
//!   function-typed values. The first arm applies only for even i greater than 5 (arr[0] -> 3 after
//!   +1); the fallback arm gives arr[1] (4). Even i > 5: 97 values, others 103: 97*3 + 103*4 = 703.
//!   The printed total (no crash) is the oracle.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (case i mod 2 of 0 when i > 5 => arr[0], _ => arr[1]);
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
