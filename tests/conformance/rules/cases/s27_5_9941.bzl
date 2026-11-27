//! case: s27_5_9941
//! doc: spec
//! section: 27.5
//! title: two closures capturing one nullable function local both see its reassignment
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2400
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe p14_two_lambdas_assign). The
//!   function-typed locals are copies of runtime-managed references read from Array elements, so
//!   they stay callable after arr.Clear(). After the reassignment g!() is 3: 4 + 5 + 3 = 12 per
//!   iteration, 2400.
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
      var h2 := lambda() => g!() + 2;
      g := arr[1];
      arr.Clear();
      acc := acc + h() + h2() + g!();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
