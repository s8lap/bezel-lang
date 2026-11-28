//! case: s27_5_9896
//! doc: spec
//! section: 27.5
//! title: control: a local stored into a field and then reassigned from another field stays usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 20300
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe r15_reassigned_from_field). Admitting
//!   twin: the program is legal and green on the base compiler; it guards the fix against over-
//!   releasing a closure local that is stored but never captured by the stored closure. G stays the
//!   zero lambda; w is reassigned to G after being stored, so Use returns 0; F() = n+100, G() = 0:
//!   per n n+100; sum = 406; 50*406 = 20300.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    var w := lambda() => n + 100;
    h.F := w;
    w := h.G;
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
