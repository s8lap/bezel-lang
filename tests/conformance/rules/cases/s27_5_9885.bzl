//! case: s27_5_9885
//! doc: spec
//! section: 27.5
//! title: a closure local captured by a lambda nested in a do-block lambda stays usable with a returned
//!   lambda
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 21000
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p17_inner_lambda_in_lambda). Trace:
//!   the inner lambda gives r() + 100 = n+101, which Apply returns, so x = n+101 and the result is
//!   2n+102; 50 * (102+104+106+108) = 21000. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Apply(f: () -> int): int
    return f();
  end Apply;

  public static method Apply2(f: () -> int, g: () -> int): int
    return f() + g();
  end Apply2;

  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    do
      var w := lambda() => Apply(lambda() => r() + 100);
      x := w();
    end;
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
