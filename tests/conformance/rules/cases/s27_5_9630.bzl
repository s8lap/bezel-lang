//! case: s27_5_9630
//! doc: spec
//! section: 27.5
//! title: a lambda that is formed in a branch and never called leaves the string local unchanged
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1790
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p02_never_runs). RED on the plain build
//!   before the fix (the over-release guard aborts); the leak-clean half needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this pins the observable half. Totals are the sum over j in
//!   0..199 of the length of what Use returns, with p = "pp" + j (len(p) = 2 + digits of j) and n = j mod
//!   8; n is at most 7, so f is never called and t stays p + "x". n = 3 returns t (len(p) + 1); every
//!   other n returns "none" + t (len(p) + 5). Total 1790.
module Conf;

import System;

public class Program
  public static method Use(p: string, n: int): string
    var t := p + "x";
    if n > 1 then
      var f := lambda() => do t := "lit"; end;
      if n = 99 then
        f();
      end if;
      if n = 3 then
        return t;
      end if;
    end if;
    return "none" + t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
