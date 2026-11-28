//! case: s27_5_9884
//! doc: spec
//! section: 27.5
//! title: a class local and a closure local captured in a do block stay usable beside a returned lambda
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 21000
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p14_class_local). Trace: Holder.F() is
//!   0; w() = 0 + (n+1) + 100 = n+101; the result is x + r() = 2n+102 = 102, 104, 106, 108; 50 * 420
//!   = 21000. n is j mod 4, each value 50 times.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var c := new Holder();
    var r := lambda() => n + 1;
    var x := 0;
    do
      var w := lambda() => c.F() + r() + 100;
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
