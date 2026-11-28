//! case: s27_5_9634
//! doc: spec
//! section: 27.5
//! title: a loop-body local broken out of before its lambda is formed reads the right value
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 349
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p09_break_before_capture). RED on the
//!   plain build before the fix (the over-release guard aborts); the leak-clean half needs the sanitizer
//!   leg the corpus runner lacks (see l2_1_9702), so this pins the observable half. Trace: each iteration
//!   binds a fresh t (27.5), and for n > 1 the lambda sets t to p + "L", the same length as p + "x", so
//!   every completed pass adds len(p) + 1 to acc. The loop completes n iterations when n <= 3 (break
//!   at i = n) and 4 when n >= 4; Use returns acc as decimal text and Main sums the text lengths over j
//!   in 0..199, with p = "pp" + j and n = j mod 8. Total 349 (computed by a hand-model script independent
//!   of the compiler).
module Conf;

import System;

public class Program
  public static method Use(p: string, n: int): string
    var acc := 0;
    var i := 0;
    while i < 4 do
      var t := p + "x";
      if i = n then
        break;
      end if;
      if n > 1 then
        var f := lambda() => do t := p + "L"; end;
        f();
      end if;
      acc := acc + t.Length;
      i := i + 1;
    end while;
    return acc.ToString();
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
