//! case: s27_5_9893
//! doc: spec
//! section: 27.5
//! title: control: a closure local aliased by a second local and stored into a field stays usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 60900
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe r11_alias_store). Admitting twin: the
//!   program is legal and green on the base compiler; it guards the fix against over-releasing a
//!   closure local that is stored but never captured by the stored closure. a and b alias one closure
//!   returning n+100; Use returns 2(n+100); F() = n+100; G() = 0: per n 3n+300; sum n=0..3 = 1218;
//!   50*1218 = 60900.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    var a := lambda() => n + 100;
    var b := a;
    h.F := b;
    return a() + b();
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
