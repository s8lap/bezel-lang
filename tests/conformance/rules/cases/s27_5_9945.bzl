//! case: s27_5_9945
//! doc: spec
//! section: 27.5
//! title: a returned closure sees the reassignment of the nullable function local it captured
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 800
//! issue: 9364
//! notes: Harvested from the #9364 review (r43-rev-m235-9364, probe p13_returned_closure_assign).
//!   The function-typed locals are copies of runtime-managed references read from Array elements,
//!   so they stay callable after arr.Clear(). Mk reassigns g to a[1] before returning k, so k()
//!   is 3 + 1 = 4; 4 times 200 is 800.
module Conf;
import System.Collections;

public class Program
  public static method Mk(a: Array<(() -> int)?>): () -> int
    var g := a[0];
    var k := lambda() => g!() + 1;
    g := a[1];
    return k;
  end Mk;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var h := Program.Mk(arr);
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
