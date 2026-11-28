//! case: s22_4_9621
//! doc: spec
//! section: 22.4
//! title: nested while loops whose out-vars are both captured by an inner lambda
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 14229
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r04). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   The outer variable g and the inner variable h are each re-declared per pass of their own loop.
module Conf;

import System;

public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    var i := 0;
    while TryLt(out var g, i, n) do
      j := 0;
      while TryLt(out var h, j, n * 10) do
        var k := lambda() => g.Length + h.Length;
        r := r + k();
        j := j + 1;
      end while;
      i := i + 1;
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
