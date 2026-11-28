//! case: s27_5_9887
//! doc: spec
//! section: 27.5
//! title: a closure local captured at two deeper sites in both if arms stays usable with a returned lambda
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 31000
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p33_two_deeper_sites). Trace: even n:
//!   x = n+101; odd n: x = n+201; the result is x + r(): n=0: 102, n=1: 204, n=2: 106, n=3: 208; 50 *
//!   620 = 31000. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    if n mod 2 = 0 then
      var w := lambda() => r() + 100;
      x := w();
    else
      var w2 := lambda() => r() + 200;
      x := w2();
    end if;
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
