//! case: s27_5_9943
//! doc: spec
//! section: 27.5
//! title: a closure that assigns a captured nullable function local is seen by the enclosing scope
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 600
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe t01_lambda_writes_captured).
//!   The function-typed locals are copies of runtime-managed references read from Array elements,
//!   so they stay callable after arr.Clear(). The closure's write is visible outside: g!() is 3;
//!   3 times 200 is 600.
module Conf;
import System.Collections;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := arr[0];
      var h := lambda() => do g := arr[1]; end;
      h();
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
