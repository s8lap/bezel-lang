//! case: s19_2_9903
//! doc: spec
//! section: 19.2
//! title: a case expression as a callee and as an operand of `=` over closure
//!   locals, in a loop
//! rule: In expression position, the ownership of the `case` result follows the
//!   arm-meet rule
//! cites: 19.2, 27.7.1, 28.3
//! expect: run
//! stdout: 10701
//! notes: Harvested from the #9472 review (r43-rev-m203-9472, probe
//!   q10_call_callee). Trace: even i calls f(2) = 2 + i, summing 200 + 9900 =
//!   10100; odd i calls g(2) = 6, summing 600; 10700; the comparison `case ... =
//!   f` holds only for i = 0, where the arm is f itself (a lambda equals only
//!   itself), +1: 10701.
module Conf;

import System;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var f: (int) -> int := lambda(x: int): int => x + i;
      var g: (int) -> int := lambda(x: int): int => x * 3;
      t := t + (case i mod 2 of 0 => f, _ => g)(2);
      if (case i of 0 => f, _ => g) = f then
        t := t + 1;
      end;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
