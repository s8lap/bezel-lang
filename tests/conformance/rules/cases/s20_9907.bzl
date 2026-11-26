//! case: s20_9907
//! doc: spec
//! section: 20
//! title: a mixed conditional returned from a method delivers the selected function value
//! rule: the first `true` condition selects its branch, the `else` branch is selected when none holds, and
//!   only the selected branch is evaluated
//! cites: 19.2, 27.1, 28.9
//! expect: run
//! stdout: 8000
//! notes: Harvested from the #9458 review (r43-rev-m183-9458, probe r05_return_cond). Value-level pin of the
//!   selected branch; the closure-release (leak) half of the fix is pinned by the gtest rows, which carry
//!   the leak oracle this corpus runner lacks.
module Conf;

import System;

public class Program
  static method P(i: int): int => i;
  static method Pick(c: bool): (int) -> int
    var g := lambda(x: int) => x * 7;
    return (if c then P else g);
  end Pick;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var f := Pick(i < 0);
      t := t + f(5);
      var f2 := Pick(i >= 0);
      t := t + f2(5);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
