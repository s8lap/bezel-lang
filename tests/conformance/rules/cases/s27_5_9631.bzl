//! case: s27_5_9631
//! doc: spec
//! section: 27.5
//! title: a string local reassigned after a lambda wrote it reads the later value
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1415
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p06_reassign_after_capture). RED on the
//!   plain build before the fix (the over-release guard aborts); the leak-clean half needs the sanitizer
//!   leg the corpus runner lacks (see l2_1_9702), so this pins the observable half. Totals are the sum
//!   over j in 0..199 of the length of what Use returns, with p = "pp" + j (len(p) = 2 + digits of j) and
//!   n = j mod 8; Modifications to a captured variable are visible outside the lambda and vice versa
//!   (27.5): for n > 1 the last write is p + "ZZ". n = 3 returns it (len(p) + 2); other n > 1 return p +
//!   "ZZ" + "q" (len(p) + 3); n <= 1 returns p + "x" + "q" (len(p) + 2). Total 1415.
module Conf;

import System;

public class Program
  public static method Use(p: string, n: int): string
    var t := p + "x";
    if n > 1 then
      var f := lambda() => do t := p + "L"; end;
      f();
      t := p + "ZZ";
      if n = 3 then
        return t;
      end if;
    end if;
    t := t + "q";
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
