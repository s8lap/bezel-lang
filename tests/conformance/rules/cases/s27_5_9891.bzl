//! case: s27_5_9891
//! doc: spec
//! section: 27.5
//! title: an aliased closure local captured in a do block stays usable with a returned lambda (control)
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 21500
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p22_alias_local). Control (green
//!   before the fix too). Trace: r and r0 are the same function (n+1); x = n+101; the result is x +
//!   2(n+1) = 3n+103 = 103, 106, 109, 112; 50 * 430 = 21500. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r0 := lambda() => n + 1;
    var r := r0;
    var x := 0;
    do
      var w := lambda() => r() + 100;
      x := w();
    end;
    return lambda() => x + r() + r0();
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
