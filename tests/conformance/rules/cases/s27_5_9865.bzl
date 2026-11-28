//! case: s27_5_9865
//! doc: spec
//! section: 27.5
//! title: a field store through an alias before a throw keeps the captured local usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 22.3, 28.9
//! expect: run
//! output: 4600
//! notes: Harvested from the #9843 review (r43-rev-c257-9843, probe a_throw). Trace: n = j mod 4 cycles 0..3,
//!   50 times each. r() = n+1; F is set to a lambda reading r, so a = F() = n+11. The alias store
//!   replaces this.F with a lambda returning 7, and r is still a live captured local at the final read.
//!   The store happens before the throw and the catch arm adds 1: return = (n+1)+(n+11)+7+1 = 2n+20; 50 *
//!   (20+22+24+26) = 4600.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public Self: Box? := null;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    var k := 0;
    try
      var me := this;
      me.F := lambda() => 7;
      throw new InvalidOperationException("x");
    catch
      var e: InvalidOperationException => k := k + 1;
    end;
    return r() + a + F() + k;
  end Use;

end Box;

public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
