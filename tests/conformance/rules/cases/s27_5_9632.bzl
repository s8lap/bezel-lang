//! case: s27_5_9632
//! doc: spec
//! section: 27.5
//! title: a string local read after returns taken before any lambda is formed
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 837
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p07_early_return_before_capture). RED on
//!   the plain build before the fix (the over-release guard aborts); the leak-clean half needs the
//!   sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half. Totals are
//!   the sum over j in 0..199 of the length of what Use returns, with p = "pp" + j (len(p) = 2 + digits
//!   of j) and n = j mod 8; n = 2 returns "early" (5) and n = 4 returns t before any lambda exists
//!   (len(p) + 1); n = 3 returns "lit" (3); every other n returns "none" (4). Total 837.
module Conf;

import System;

public class Program
  public static method Use(p: string, n: int): string
    var t := p + "x";
    if n = 2 then
      return "early";
    end if;
    if n = 4 then
      return t;
    end if;
    if n > 1 then
      var f := lambda() => do t := "lit"; end;
      f();
      if n = 3 then
        return t;
      end if;
    end if;
    return "none";
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
