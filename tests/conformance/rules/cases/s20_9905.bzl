//! case: s20_9905
//! doc: spec
//! section: 20
//! title: a mixed function-reference/closure conditional leaves the closure usable afterwards
//! rule: the first `true` condition selects its branch, the `else` branch is selected when none holds, and
//!   only the selected branch is evaluated
//! cites: 19.2, 27.1, 28.9
//! expect: run
//! stdout: 15400
//! notes: Harvested from the #9458 review (r43-rev-m183-9458, probe r02_use_after). Value-level pin of the
//!   selected branch; the closure-release (leak) half of the fix is pinned by the gtest rows, which carry
//!   the leak oracle this corpus runner lacks.
module Conf;

import System;

public class Program
  static method P(i: int): int => i;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x * 7;
      var f := (if i < 0 then P else g);
      t := t + f(5);
      t := t + g(1);
      var f2 := (if i < 0 then P else g);
      t := t + f2(2) + g(3);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
