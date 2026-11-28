//! case: s22_4_9631
//! doc: spec
//! section: 22.4
//! title: a captured out-var read after the loop but still inside the enclosing `if` block
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 2772
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r23). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   The enclosing block of the loop is the `if` body, so the variable is in scope for the read after the loop and ends with the block.
module Conf;

import System;

public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    if n >= 0 then
      while TryLt(out var g, j, n) do
        var k := lambda() => g.Length;
        r := r + k();
        j := j + 1;
      end while;
      r := r + g.Length;
    end if;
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
