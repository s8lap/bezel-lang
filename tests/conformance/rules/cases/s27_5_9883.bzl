//! case: s27_5_9883
//! doc: spec
//! section: 27.5
//! title: a closure local first captured in a do block whose body throws, caught in the method, stays
//!   usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 10800
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p09_throw_caught). Trace: w() = n+101.
//!   n=0: x = 101 + 0, result 101+1 = 102; n=1: x = 102 + 1 = 103, result 103+2 = 105; n=2 and n=3:
//!   Fail throws and x := 1, results 1+3 = 4 and 1+4 = 5; 50 * (102+105+4+5) = 10800. n is j mod 4,
//!   each value 50 times.
module Conf;

public class Program
  public static method Fail(k: int): int
    if k > 1 then
      throw new InvalidOperationException("boom");
    end if;
    return k;
  end Fail;

  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    try
      do
        var w := lambda() => r() + 100;
        var a := w();
        x := a + Fail(n);
      end;
    catch
      InvalidOperationException => x := 1;
    end try;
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
