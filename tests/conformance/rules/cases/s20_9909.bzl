//! case: s20_9909
//! doc: spec
//! section: 20
//! title: a mixed conditional live across early returns yields the selected function's result on every path
//! rule: the first `true` condition selects its branch, the `else` branch is selected when none holds, and
//!   only the selected branch is evaluated
//! cites: 19.2, 27.1, 28.9
//! expect: run
//! stdout: 4194
//! notes: Harvested from the #9458 review (r43-rev-m183-9458, probe s06_early_return_throw). Value-level pin
//!   of the selected branch; the closure-release (leak) half of the fix is pinned by the gtest rows,
//!   which carry the leak oracle this corpus runner lacks.
module Conf;

import System;

public class Program
  static method P(i: int): int => i;
  static method Go(i: int): int
    var g := lambda(x: int) => x * 7;
    var f := (if i < 0 then P else g);
    if i = 3 then
      return 1;
    end if;
    if i > 100 then
      return f(1);
    end if;
    return f(5);
  end Go;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Go(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
