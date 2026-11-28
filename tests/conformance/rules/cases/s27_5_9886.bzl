//! case: s27_5_9886
//! doc: spec
//! section: 27.5
//! title: a closure local and the enclosing instance captured in a do block stay usable with a returned
//!   lambda
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 21600
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p24_captured_this). Trace: K = 3; w()
//!   = (n+1) + 3 + 100 = n+104; the result is x + r() = 2n+105 = 105, 107, 109, 111; 50 * 432 =
//!   21600. n is j mod 4, each value 50 times.
module Conf;

public class Counter
  public K: int := 3;

  public method Make(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    do
      var w := lambda() => r() + K + 100;
      x := w();
    end;
    return lambda() => x + r();
  end Make;
end Counter;

public class Program

  public static method Main(): int
    var total := 0;
    var c := new Counter();
    for var j in 0 ..< 200 do
      var f := c.Make(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
