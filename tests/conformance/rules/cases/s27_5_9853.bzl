//! case: s27_5_9853
//! doc: spec
//! section: 27.5
//! title: a string local captured in an untaken branch gives the right sum when the branch
//!   returns early
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 17495
//! notes: Harvested from the #9696 (r43-rev-c179-9696) review (probes p04, p06, p07, p09, p12,
//!   p18). For odd j (n = 9) the lambda is formed, f() = Lt >= 4 > 3 so the call returns
//!   11; for even j the branch is skipped and the call returns Lt + 100. t = s0 + "x" has
//!   2 + digits(j) + 1 characters, written Lt. Over j = 0..299 digits(j) is 1 for 10
//!   values, 2 for 90, 3 for 200, which sum to 790. Trace: 150 odd j give 1650; the 150
//!   even j give 150 * 103 + the sum of digits(j) over even j below 300 (395) = 15845.
//!   Total 17495. Measured on the parent of the #9696 fix: same stdout and exit code
//!   there, so this row is leak-only on the base (a corpus run row cannot see a leak) and
//!   guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var t := s0 + "x";
    if n > 5 then
      var f := lambda() => t.Length;
      if f() > 3 then
        return 11;
      end if;
      var u := t.Length;
      if u > 0 then return u; end if;
    end if;
    if n < 0 then return 5; end if;
    return t.Length + 100;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Use("zz" + j.ToString(), (j mod 2) * 9);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
