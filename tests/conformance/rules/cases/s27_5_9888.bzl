//! case: s27_5_9888
//! doc: spec
//! section: 27.5
//! title: a closure local captured in a loop body that runs zero times on some calls stays usable
//! rule: For `for` loop variables, each iteration produces a fresh binding. A lambda captured inside the
//!   body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! output: 1700
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p37_zero_iter_loop). Trace: the loop
//!   runs n times adding r() + i = n+1+i. n=0: x=0, result 1; n=1: x=2, result 2+2 = 4; n=2: x=3+4 =
//!   7, result 7+3 = 10; n=3: x=4+5+6 = 15, result 15+4 = 19; 50 * (1+4+10+19) = 1700. n is j mod 4,
//!   each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    for var i in 0 ..< n do
      var w := lambda() => r() + i;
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
