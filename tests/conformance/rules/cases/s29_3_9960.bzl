//! case: s29_3_9960
//! doc: spec
//! section: 29.3
//! title: an iterator that forms a lambda in a branch and yields the written local
//! rule: A method that uses `yield return` or `yield break` is an **iterator method**.
//! cites: 29.3, 27.5, 28.9
//! expect: run
//! stdout: 1910
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p11_iterator). RED on the plain build
//!   before the fix (the over-release guard aborts); the leak-clean half needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this pins the observable half. Totals are the sum over j in
//!   0..199 of the length of what Use returns, with p = "pp" + j (len(p) = 2 + digits of j) and n = j mod
//!   8; The local t lives in the iterator's state-machine frame. For n > 1 the sequence is len(p) + 1
//!   (the lambda-written p + "L") twice; for n <= 1 it is len(p) + 1 once. Total 1910.
module Conf;

import System;

public class Program
  public static method Gen(p: string, n: int): IEnumerable<int>
    var t := p + "x";
    if n > 1 then
      var f := lambda() => do t := p + "L"; end;
      f();
      yield return t.Length;
    end if;
    yield return t.Length;
  end Gen;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      for var x in Gen("pp" + j.ToString(), j mod 8) do
        total := total + x;
      end for;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
