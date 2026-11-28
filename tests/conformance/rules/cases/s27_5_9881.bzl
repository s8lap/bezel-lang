//! case: s27_5_9881
//! doc: spec
//! section: 27.5
//! title: a closure local first captured in a loop body that breaks and also by a returned lambda stays
//!   usable
//! rule: For `for` loop variables, each iteration produces a fresh binding. A lambda captured inside the
//!   body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! output: 2500
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p06_break). Trace: the loop adds r() +
//!   i = n+1+i for i = 0..n then breaks. n=0: x=1, result 1+1 = 2; n=1: x=2+3 = 5, result 5+2 = 7;
//!   n=2: x=3+4+5 = 12, result 12+3 = 15; n=3: x=4+5+6+7 = 22, result 22+4 = 26; 50 * (2+7+15+26) =
//!   2500. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    for var i in 0 ..< 5 do
      var w := lambda() => r() + i;
      x := x + w();
      if i >= n then
        break;
      end if;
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
