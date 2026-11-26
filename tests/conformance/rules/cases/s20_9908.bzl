//! case: s20_9908
//! doc: spec
//! section: 20
//! title: a function value selected by a mixed conditional keeps its closure after the source is reassigned
//! rule: the first `true` condition selects its branch, the `else` branch is selected when none holds, and
//!   only the selected branch is evaluated
//! cites: 19.2, 27.1, 28.9
//! expect: run
//! stdout: 10000
//! notes: Harvested from the #9458 review (r43-rev-m183-9458, probe r07_reassign). Value-level pin of the
//!   selected branch; the closure-release (leak) half of the fix is pinned by the gtest rows, which carry
//!   the leak oracle this corpus runner lacks. Reassigning g does not change what f already selected (the
//!   value selected is a copy of the function value).
module Conf;

import System;

public class Program
  static method P(i: int): int => i;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x * 7;
      var f := (if i < 0 then P else g);
      g := lambda(x: int) => x * 3;
      t := t + f(5) + g(5);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
