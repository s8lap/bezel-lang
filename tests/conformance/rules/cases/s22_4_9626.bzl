//! case: s22_4_9626
//! doc: spec
//! section: 22.4
//! title: a while with a captured out-var inside a block-bodied lambda is read correctly
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 5544
//! issue: 9717
//! notes: Harvested from the #9717 review (r43-rev-c182ff-9717, probe r12). The inline `out var` of a `while` condition is
//!   scoped to the enclosing block from the call onward (22.4) and a lambda reads the variable it captures (27.5); the
//!   string reference each pass is given back exactly once (28.9). The value is summed over 200 calls Use(0..199); the
//!   release half needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   The enclosing lambda is called twice, so the loop and its variable are formed twice per Use call.
module Conf;

import System;

public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var f := lambda(): int => do
      var q := 0;
      var m := 0;
      while TryLt(out var g, m, n) do
        var k := lambda() => g.Length;
        q := q + k();
        m := m + 1;
      end while;
      return q + g.Length;
    end;
    return f() + f();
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
