//! case: s27_5_9850
//! doc: spec
//! section: 27.5
//! title: a string local captured by a lambda formed after break and continue exits gives the
//!   right sum
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 566
//! notes: Harvested from the #9696 (r43-rev-c179-9696) review (probes p04, p06, p07, p09, p12,
//!   p18). The lambda is formed only when the loop reaches i = 3. t = s0 + "x" has 2 +
//!   digits(j) + 1 characters, written Lt. Over j = 0..299 digits(j) is 1 for 10 values, 2
//!   for 90, 3 for 200, which sum to 790. Trace: with n = j mod 6 the loop breaks at i = n
//!   before the site for n = 0, 1, 2, 3, so only n = 4 and n = 5 reach it and add Lt = 3 +
//!   digits(j). There are 100 such j: 2 below 10, 30 in 10..99 and 68 in 100..299, with
//!   digits 2 * 1 + 30 * 2 + 68 * 3 = 266, so the total is 300 + 266 = 566. Measured on
//!   the parent of the #9696 fix: same stdout and exit code there, so this row is
//!   leak-only on the base (a corpus run row cannot see a leak) and guards against a
//!   double release or early free.
module Conf;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var t := s0 + "x";
    var s := 0;
    for var i in 0 ..< 5 do
      if i = n then break; end if;
      if i = 1 then continue; end if;
      if i = 3 then
        var f := lambda() => t.Length;
        s := s + f();
      end if;
    end for;
    return s;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Use("zz" + j.ToString(), j mod 6);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
