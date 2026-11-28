//! case: s27_5_9831
//! doc: spec
//! section: 27.5
//! title: a loop-body closure local returned after a break reads that iteration's capture
//! rule: each execution of its declaration binds a fresh variable, so a lambda formed after it
//!   captures that execution's variable, and a later iteration's initializer writes a
//!   different one.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 5300
//! notes: Harvested from the #9704 (r43-rev-c175-9704) review (probes c07, c08, c09, c16, c17).
//!   r is declared in the loop body, so each iteration binds a fresh r and k (27.5). For n
//!   = 3 the loop breaks in its first iteration and Use returns res, which is 100. For n =
//!   0, 1, 2 the call returns r formed in iteration k = 1, which reads n + 1 = 1, 2, 3.
//!   Trace: 100 + 1 + 2 + 3 = 106 per four calls, and 50 groups give 5300. Measured on the
//!   parent of the #9704 fix: same stdout and exit code there, so this row is leak-only on
//!   the base (a corpus run row cannot see a leak) and guards against a double release or
//!   early free.
module Conf;
import System;
public class Program
  public static method Use(n: int): () -> int
    var res := lambda() => 100;
    for var k in 0 ..< 2 do
      var r := lambda() => n + k;
      if n = 3 then
        break;
      end if;
      if k = 1 then
        return r;
      end if;
    end for;
    return res;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
