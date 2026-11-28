//! case: s27_5_9895
//! doc: spec
//! section: 27.5
//! title: control: a local reassigned from a field on one path then stored stays usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 30800
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe u03_cond_init_from_field). Admitting
//!   twin: the program is legal and green on the base compiler; it guards the fix against over-
//!   releasing a closure local that is stored but never captured by the stored closure. G starts as
//!   the zero lambda. n=0: w=100, F=100, G=0 -> 200; n=1: w=101, F=101, G=1 -> 203; n=2: w := G (the
//!   previous iteration's n=1 lambda, returning 1), F=1, G=2: 1+1+2 = 4; n=3: w=103: 103+103+3 = 209;
//!   cycle 616; 50*616 = 30800.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    var w := lambda() => n + 100;
    if n = 2 then
      w := h.G;
    end if;
    h.F := w;
    h.G := lambda() => n;
    return w();
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4, h) + h.F() + h.G();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
