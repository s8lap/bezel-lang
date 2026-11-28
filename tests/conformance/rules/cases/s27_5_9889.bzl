//! case: s27_5_9889
//! doc: spec
//! section: 27.5
//! title: a closure local whose first capture follows a break in a while loop stays usable with a returned
//!   one
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 2000
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p39_break_before_capture). Trace: each
//!   pass increments i, leaves when i > n, else adds r() + i = n+1+i. n=0: x=0, result 1; n=1: x=3,
//!   result 3+2 = 5; n=2: x=4+5 = 9, result 9+3 = 12; n=3: x=5+6+7 = 18, result 18+4 = 22; 50 *
//!   (1+5+12+22) = 2000. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    var i := 0;
    while i < 3 do
      i := i + 1;
      if i > n then
        break;
      end if;
      var w := lambda() => r() + i;
      x := x + w();
    end while;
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
