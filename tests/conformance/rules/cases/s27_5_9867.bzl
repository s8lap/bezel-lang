//! case: s27_5_9867
//! doc: spec
//! section: 27.5
//! title: a field store through an alias of this, to a base-class field, keeps the captured local usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 22.3, 28.9
//! expect: run
//! output: 4400
//! notes: Harvested from the #9843 review (r43-rev-c257-9843, probe g_sub). Trace: n = j mod 4 cycles 0..3, 50
//!   times each. r() = n+1; F is set to a lambda reading r, so a = F() = n+11. The alias store replaces
//!   this.F with a lambda returning 7, and r is still a live captured local at the final read. F is
//!   declared in Base; the store goes through an alias of this in the subclass. Return = 2n+19; 50 * 88 =
//!   4400.
module Conf;

public class Base
  public F: () -> int := lambda() => 0;
end Base;

public class Box: Base
  public method Use(n: int): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    var me := this;
    me.F := lambda() => 7;
    return r() + a + F();
  end Use;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
