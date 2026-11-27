//! case: s27_5_9940
//! doc: spec
//! section: 27.5
//! title: a captured nullable function local reassigned after the closure is formed is seen updated by it
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1400
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe p08_assign_after_bind). The
//!   function-typed locals are copies of runtime-managed references read from Array elements, so
//!   they stay callable after arr.Clear(). After g := arr[1], h() is 3 + 1 = 4 and g!() is 3: 7
//!   per iteration, 1400.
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
      var h := lambda() => g!() + 1;
      g := arr[1];
      arr.Clear();
      acc := acc + h() + g!();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
