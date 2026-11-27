//! case: s27_5_9942
//! doc: spec
//! section: 27.5
//! title: a nullable function local swapped after two closure reads is seen swapped by the closure
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 6400
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe t10_swap). The function-typed
//!   locals are copies of runtime-managed references read from Array elements, so they stay
//!   callable after arr.Clear(). After the swap g is 3 and k is 2, so h() is 32; 32 times 200 is
//!   6400.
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
      var k := arr[1];
      var h := lambda() => g!() * 10 + k!();
      var t := g;
      g := k;
      k := t;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
