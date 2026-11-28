//! case: s22_4_9632
//! doc: spec
//! section: 22.4
//! title: an inline out-var written by a deeper lambda in a loop reads the written value
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! stdout: 400
//! issue: 9773
//! notes: Harvested from the #9773 review (r43-rev-c214-9773, probe p16_inline_out_var_captured_deeper). RED
//!   on the plain build before the fix (the over-release guard aborts); the leak-clean half needs the
//!   sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half. Totals are
//!   the sum over j in 0..199 of the length of what Use returns, with p = "pp" + j (len(p) = 2 + digits
//!   of j) and n = j mod 8; On the base this shape only leaked under ASan (the dropped null store,
//!   reviewer's note 2), so this pins only the output. The out-var t is in scope for the whole `if` body
//!   (22.4); for n > 1 the lambda writes p + "L". Per pass k the value is p + k (len(p) + 1) or p + "L"
//!   (len(p) + 1), so Use returns 3 * (len(p) + 1) as text. Total 400.
module Conf;

import System;

public class Program
  public static method Get(p: string, k: int, out r: string): bool
    r := p + k.ToString();
    return true;
  end Get;

  public static method Use(p: string, n: int): string
    var acc := 0;
    for var k in 0 ..< 3 do
      if Get(p, k, out var t) then
        if n > 1 then
          var f := lambda() => do t := p + "L"; end;
          f();
        end if;
        acc := acc + t.Length;
      end if;
    end for;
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
