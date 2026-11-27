//! case: s27_5_9946
//! doc: spec
//! section: 27.5
//! title: a nullable function local carried across loop iterations is captured and read after Clear
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1200
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe p06_loop_carried). The
//!   function-typed locals are copies of runtime-managed references read from Array elements, so
//!   they stay callable after arr.Clear(). Even i: g is 2, h() is 3, 3 + 2 = 5. Odd i: g is 3,
//!   h() is 4, 4 + 3 = 7. 100 times 5 plus 100 times 7 is 1200.
module Conf;
import System.Collections;

public class Program
  public static method Main()
    var acc := 0;
    var g: (() -> int)? := null;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      g := arr[i mod 2];
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + h() + g!();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
