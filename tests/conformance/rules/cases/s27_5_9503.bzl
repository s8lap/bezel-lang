//! case: s27_5_9503
//! doc: spec
//! section: 27.5
//! title: a conditional store to this.F inside a nested lambda called in a loop keeps the captured cell live
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted
//!   (below).
//! cites: 27.5, 28.9
//! expect: run
//! output: 4400
//! notes: Harvested from the #9849 review (r43-rev-c264-9849, probe n10_if_in_lambda_loop). Use(n) captures r
//!   = n + 1 and stores F := r() + 10, so a = n + 11. g(k) stores F := 7 for k = 1 and 2, so each call
//!   returns 2n + 19. Over j = 0..199, n = j mod 4 sums to 300 and the 200 calls add 19 or 23 each: 2 *
//!   300 + 19 * 200 = 4400. Run rows cannot see a leak; the base failure here is a use-after-free of r's
//!   captured cell.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    var me := this;
    var g := lambda(t: int) => do
      if t > 0 then me.F := lambda() => 7; end if;
      return 0;
    end;
    for var k in 0 ..< 3 do
      var z := g(k);
    end for;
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
