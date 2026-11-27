//! case: s27_5_9944
//! doc: spec
//! section: 27.5
//! title: a captured nullable function local that starts null reads as null in the closure until assigned
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 800
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe t12_null_element). The
//!   function-typed locals are copies of runtime-managed references read from Array elements, so
//!   they stay callable after arr.Clear(). The harness clears the two default elements and adds
//!   null and a lambda. h() is 1 while g is null and 3 after g := arr[1]: 4 per iteration, 800.
module Conf;
import System.Collections;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(null);
      arr.Add(lambda() => 3);
      var g := arr[0];
      var h := lambda() => (if g is null then 1 else g!());
      acc := acc + h();
      g := arr[1];
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
