//! case: s27_5_9994
//! doc: spec
//! section: 27.5
//! title: a closure stored into G and a capturer stored into F both keep the captured local usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 22794
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe v04_fresh_and_stored). Both G (a fresh
//!   lambda capturing r) and F (the capturer w) are stored while r is also returned.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    h.G := lambda() => r() + 7;
    if n = 2 then
      h.F := w;
    end if;
    return r;
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      var f := Use(j mod 4, h);
      total := total + f() + h.F() + h.G();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
