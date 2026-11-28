//! case: s27_5_9998
//! doc: spec
//! section: 27.5
//! title: the issue repro: a capturer stored on one path and another lambda returned on a second path
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 21048
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe p01_issue). The returned lambda on n =
//!   3 is capture-free; the stored w still reads r. n=0: f=1; n=1: f=2 and F := w (r()+100 = 102);
//!   n=2: f=3; n=3: f=9 (the returned capture-free lambda). First cycle 1+0, 2+102, 3+102, 9+102 =
//!   321; every later cycle 1+102, 2+102, 3+102, 9+102 = 423; 321 + 49*423 = 21048.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    if n = 1 then
      h.F := w;
    end if;
    if n = 3 then
      return lambda() => 9;
    end if;
    return r;
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      var f := Use(j mod 4, h);
      total := total + f() + h.F();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
