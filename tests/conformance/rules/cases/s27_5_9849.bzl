//! case: s27_5_9849
//! doc: spec
//! section: 27.5
//! title: a string local reassigned before a lambda in an untaken branch keeps its value on
//!   both paths
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2290
//! notes: Harvested from the #9696 (r43-rev-c179-9696) review (probes p04, p06, p07, p09, p12,
//!   p18). Both paths return the length of t after the reassignment (27.5). t = s0 + "x"
//!   has 2 + digits(j) + 1 characters, written Lt. Over j = 0..299 digits(j) is 1 for 10
//!   values, 2 for 90, 3 for 200, which sum to 790. Trace: every call returns Lt + 2 = 5 +
//!   digits(j), so the total is 5 * 300 + 790 = 2290. Measured on the parent of the #9696
//!   fix: same stdout and exit code there, so this row is leak-only on the base (a corpus
//!   run row cannot see a leak) and guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var t := s0 + "x";
    if n < 0 then return 1; end if;
    t := t + "yy";
    if n > 5 then
      var f := lambda() => t.Length;
      return f();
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
