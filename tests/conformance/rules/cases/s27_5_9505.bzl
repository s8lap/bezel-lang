//! case: s27_5_9505
//! doc: spec
//! section: 27.5
//! title: a nested lambda storing F of a different Box object leaves this object's closure intact
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted
//!   (below).
//! cites: 27.5, 28.9
//! expect: run
//! output: 5500
//! notes: Harvested from the #9849 review (r43-rev-c264-9849, probe n5_nested_other_obj). Use(n) captures r =
//!   n + 1 and stores F := r() + 10, so a = n + 11. The nested store targets o, a different Box from
//!   this, so this.F is untouched and each call returns 3n + 23. Over j = 0..199, n = j mod 4 sums to 300
//!   and the 200 calls add 19 or 23 each: 3 * 300 + 23 * 200 = 5500. Run rows cannot see a leak; the base
//!   failure here is a use-after-free of r's captured cell. Base-green control for s27_5_9500..9503.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    var me := this;
    var g := lambda() => do o.F := lambda() => 7; return 0; end;
    var z := g();
    return r() + a + F();
  end Use;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    using var b := new Box();
    using var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
