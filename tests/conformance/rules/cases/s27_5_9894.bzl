//! case: s27_5_9894
//! doc: spec
//! section: 27.5
//! title: control: a local read from a field then stored and the fields overwritten stays usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 2300
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe r12b_local_from_field_overwritten).
//!   Admitting twin: the program is legal and green on the base compiler; it guards the fix against
//!   over-releasing a closure local that is stored but never captured by the stored closure. b is the
//!   closure n+7 read out of G; both fields are overwritten afterwards, so F() = 2 and G() = 1 and
//!   Use returns b() = n+7: per n n+10; sum = 46; 50*46 = 2300.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    h.G := lambda() => n + 7;
    var b := h.G;
    h.F := b;
    h.G := lambda() => 1;
    h.F := lambda() => 2;
    return b();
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
