//! case: s22_4_9629
//! doc: spec
//! section: 22.4
//! title: an out-var of function type captured by a lambda and returned from inside the loop
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 60100
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r19). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   The out-var is itself a closure (n + j); the lambda calls it and so does the early return.
module Conf;

import System;

public class Program
  public static method TryLtN(out x: () -> int, j: int, n: int): bool x := lambda() => n + j; return j < 3; end TryLtN;
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    while TryLtN(out var h, j, n) do
      var k := lambda() => h();
      r := r + k();
      if j = 1 then
        return r + h();
      end if;
      j := j + 1;
    end while;
    return r;
  end Use;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + Use(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
