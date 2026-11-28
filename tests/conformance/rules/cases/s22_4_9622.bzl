//! case: s22_4_9622
//! doc: spec
//! section: 22.4
//! title: two out-vars of one while condition, both captured, both read after the loop
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 6556
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r06). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   Both variables are in scope from the call onward, so the reads after the loop see the last pass.
module Conf;

import System;

public class Program
  public static method TryTwo(out a: string, out b: string, j: int, n: int): bool a := $"s{n + j}"; b := $"tt{n * 2 + j}"; return j < 3; end TryTwo;
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    while TryTwo(out var a, out var b, j, n) do
      var k := lambda() => a.Length + b.Length;
      r := r + k();
      j := j + 1;
    end while;
    return r + a.Length + b.Length;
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
