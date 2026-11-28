//! case: s27_5_9882
//! doc: spec
//! section: 27.5
//! title: a closure local first captured in a loop body that continues, and by a returned lambda, stays
//!   usable
//! rule: For `for` loop variables, each iteration produces a fresh binding. A lambda captured inside the
//!   body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! output: 2300
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p07_continue). Trace: only odd i (1
//!   and 3) add r() + i = n+1+i, so x = (n+2) + (n+4) = 2n+6 and the result is x + r() = 3n+7 = 7,
//!   10, 13, 16; 50 * 46 = 2300. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    for var i in 0 ..< 5 do
      var w := lambda() => r() + i;
      if i mod 2 = 0 then
        continue;
      end if;
      x := x + w();
    end for;
    return lambda() => x + r();
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
