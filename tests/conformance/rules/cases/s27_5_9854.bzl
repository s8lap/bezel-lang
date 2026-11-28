//! case: s27_5_9854
//! doc: spec
//! section: 27.5
//! title: a lambda in an untaken branch that mutates its captured string sees its own writes
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2985
//! notes: Harvested from the #9696 (r43-rev-c179-9696) review (probes p04, p06, p07, p09, p12,
//!   p18). Each call of the lambda appends "z" to the shared t and returns its length
//!   (27.5). t = s0 + "x" has 2 + digits(j) + 1 characters, written Lt. Over j = 0..299
//!   digits(j) is 1 for 10 values, 2 for 90, 3 for 200, which sum to 790. Trace: for odd j
//!   the two calls return Lt + 1 and Lt + 2, so 2 * Lt + 3; for even j the call returns
//!   Lt. Odd j (150 of them, digits sum 5 + 90 + 300 = 395): 2 * (3 + d) + 3 = 9 + 2d
//!   each, so 1350 + 790 = 2140. Even j (150, digits sum 395): 3 + d each, so 450 + 395 =
//!   845. Total 2985. Measured on the parent of the #9696 fix: same stdout and exit code
//!   there, so this row is leak-only on the base (a corpus run row cannot see a leak) and
//!   guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var t := s0 + "x";
    if n > 5 then
      var f := lambda() => do t := t + "z"; return t.Length; end;
      var a := f();
      return a + f();
    end if;
    return t.Length;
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
