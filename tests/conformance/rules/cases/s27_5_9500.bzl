//! case: s27_5_9500
//! doc: spec
//! section: 27.5
//! title: a lambda parameter that stores into this object's field keeps the captured cell live
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted
//!   (below).
//! cites: 27.5, 28.9
//! expect: run
//! output: 4400
//! notes: Harvested from the #9849 review (r43-rev-c264-9849, probe n6_param_lambda). Use(n) captures r = n +
//!   1 and stores F := r() + 10, so a = n + 11. g(me) stores F := 7, so the final F() is 7 and each call
//!   returns (n + 1) + (n + 11) + 7 = 2n + 19. Over j = 0..199, n = j mod 4 sums to 300 and the 200 calls
//!   add 19 or 23 each: 2 * 300 + 19 * 200 = 4400. Run rows cannot see a leak; the base failure here is a
//!   use-after-free of r's captured cell.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    var me := this;
    var g := lambda(x: Box) => do x.F := lambda() => 7; return 0; end;
    var z := g(me);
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
