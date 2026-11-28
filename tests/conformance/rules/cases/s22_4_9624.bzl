//! case: s22_4_9624
//! doc: spec
//! section: 22.4
//! title: out-vars from two calls joined by `and` in one while condition, both captured
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 4878
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r08). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   The second call runs only while the first returns true; g keeps the value of its last call after the loop.
module Conf;

import System;

public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    while TryLt(out var g, j, n) and TryLt(out var h, j, n + 5) do
      var k := lambda() => g.Length + h.Length;
      r := r + k();
      j := j + 1;
    end while;
    return r + g.Length;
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
