//! case: s27_5_9852
//! doc: spec
//! section: 27.5
//! title: string locals captured by lambdas formed in two exclusive branches both give the
//!   right sum
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1226
//! notes: Harvested from the #9696 (r43-rev-c179-9696) review (probes p04, p06, p07, p09, p12,
//!   p18). n = 0 returns Lt, n = 1 returns Lt + 1 and n = 2 returns 0. t = s0 + "x" has 2
//!   + digits(j) + 1 characters, written Lt. Over j = 0..299 digits(j) is 1 for 10 values,
//!   2 for 90, 3 for 200, which sum to 790. Trace: the 100 calls with n = 0 (j = 0, 3,
//!   ..., 297) sum Lt = 3 + digits(j) to 300 + (4 + 60 + 198 = 262) = 562; the 100 calls
//!   with n = 1 (j = 1, 4, ..., 298) return Lt + 1 = 4 + digits(j) and sum to 400 + (3 +
//!   60 + 201 = 264) = 664. Total 562 + 664 = 1226. Measured on the parent of the #9696
//!   fix: same stdout and exit code there, so this row is leak-only on the base (a corpus
//!   run row cannot see a leak) and guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var t := s0 + "x";
    if n = 0 then
      var f := lambda() => t.Length;
      return f();
    elif n = 1 then
      var g := lambda() => t.Length + 1;
      return g();
    end if;
    return 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 300 do
      total := total + Use("zz" + j.ToString(), j mod 3);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
