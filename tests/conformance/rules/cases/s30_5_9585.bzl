//! case: s30_5_9585
//! doc: spec
//! section: 30.5
//! title: an async method that returns the local before its lambda is formed hands back the intact string
//! rule: `Task` and `Task<T>` for copyable value type ([§15.3](#sec-move-only-value-types)), `string`, or
//!   runtime-managed T: produced as today; no ownership obligation crosses the await boundary.
//! cites: 30.1, 27.5, 28.9
//! expect: run
//! stdout: 1090
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p10c_async_early_return_before_capture).
//!   RED on the plain build before the fix (the over-release guard aborts); the leak-clean half needs the
//!   sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half. Totals are
//!   the sum over j in 0..199 of the length of what Use returns, with p = "pp" + j (len(p) = 2 + digits
//!   of j) and n = j mod 8; Sibling of s30_5_9583. n = 2 returns t before the await and before any lambda
//!   exists; later paths return p + "x" or the lambda-written p + "L", all of length len(p) + 1. Every
//!   path returns a string of length len(p) + 1. Total 1090.
module Conf;

import System;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Use(p: string, n: int): Task<string>
    var t := p + "x";
    if n = 2 then
      return t;
    end if;
    var w := await Tick();
    if n > 1 then
      var f := lambda() => do t := p + "L"; end;
      f();
      var w2 := await Tick();
    end if;
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("pp" + j.ToString(), j mod 8).Result.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
