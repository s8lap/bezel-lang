//! case: s27_5_9851
//! doc: spec
//! section: 27.5
//! title: a string local captured by a lambda formed after a conditional throw gives the right
//!   sum
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1264
//! notes: Harvested from the #9696 (r43-rev-c179-9696) review (probes p04, p06, p07, p09, p12,
//!   p18). Three paths by n = j mod 3: n = 0 returns 0, n = 1 throws and the catch returns
//!   7, n = 2 forms the lambda and returns Lt. t = s0 + "x" has 2 + digits(j) + 1
//!   characters, written Lt. Over j = 0..299 digits(j) is 1 for 10 values, 2 for 90, 3 for
//!   200, which sum to 790. Trace: 100 calls return 7 = 700; the 100 calls with j mod 3 =
//!   2 return 3 + digits(j): 3 * 100 + (3 * 1 + 30 * 2 + 67 * 3 = 264) = 564. Total 700 +
//!   564 = 1264. Measured on the parent of the #9696 fix: same stdout and exit code there,
//!   so this row is leak-only on the base (a corpus run row cannot see a leak) and guards
//!   against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var t := s0 + "x";
    var r := 0;
    try
      if n = 1 then throw new Exception("a"); end if;
      if n > 1 then
        var f := lambda() => t.Length;
        r := f();
      end if;
    catch
      Exception => do r := 7; end
    end try;
    return r;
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
