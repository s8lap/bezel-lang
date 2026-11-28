//! case: s27_5_9995
//! doc: spec
//! section: 27.5
//! title: a stored capturer whose captured local is written inside another lambda sees the written value
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 25800
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe
//!   v05_stored_capturer_r_written_in_lambda). Captured variables are shared between every lambda
//!   that captures them, so the write in k is visible to w.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var k := lambda() => do
      r := lambda() => 50;
    end;
    h.F := w;
    if n = 1 then
      k();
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
