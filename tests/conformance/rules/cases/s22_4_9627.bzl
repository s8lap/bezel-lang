//! case: s22_4_9627
//! doc: spec
//! section: 22.4
//! title: a captured out-var of a while condition when the body throws a caught exception
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 201382
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r15). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   The throw at j = 1 leaves the loop, so the reference is given back on the exception edge; the catch adds 1000.
module Conf;

import System;

public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    try
      while TryLt(out var g, j, n) do
        var k := lambda() => g.Length;
        r := r + k();
        if j = 1 then
          throw new ArgumentException("x");
        end if;
        j := j + 1;
      end while;
    catch ArgumentException => r := r + 1000;
    end try;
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
