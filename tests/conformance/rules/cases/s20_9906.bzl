//! case: s20_9906
//! doc: spec
//! section: 20
//! title: nested mixed conditionals over function values select the one branch whose condition holds
//! rule: the first `true` condition selects its branch, the `else` branch is selected when none holds, and
//!   only the selected branch is evaluated
//! cites: 19.2, 27.1, 28.9
//! expect: run
//! stdout: 8400
//! notes: Harvested from the #9458 review (r43-rev-m183-9458, probe r03_nested). Value-level pin of the
//!   selected branch; the closure-release (leak) half of the fix is pinned by the gtest rows, which carry
//!   the leak oracle this corpus runner lacks.
module Conf;

import System;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x * 7;
      var f := (if i < 0 then P else (if i < -1 then Q else g));
      t := t + f(5);
      var f2 := (if i >= 0 then (if i >= 0 then g else Q) else P);
      t := t + f2(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
