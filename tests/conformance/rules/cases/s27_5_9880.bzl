//! case: s27_5_9880
//! doc: spec
//! section: 27.5
//! title: a closure local captured by two argument lambdas and a returned lambda stays usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 3200
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p04_arg_lambda_twice). Trace: r() =
//!   n+1; x = (n+2) + (n+3) = 2n+5; y = n+4; the returned lambda gives x + y + r() = 4n+10 = 10, 14,
//!   18, 22; 50 * 64 = 3200. n is j mod 4, each value 50 times.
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
    var x := Apply2(lambda() => r() + 1, lambda() => r() + 2);
    var y := Apply(lambda() => r() + 3);
    return lambda() => x + y + r();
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
