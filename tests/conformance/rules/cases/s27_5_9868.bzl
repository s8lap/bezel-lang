//! case: s27_5_9868
//! doc: spec
//! section: 27.5
//! title: a field store through an alias of another object leaves this.F in place
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 22.3, 28.9
//! expect: run
//! output: 5500
//! notes: Harvested from the #9843 review (r43-rev-c257-9843, probe a_other). Control: the stores go to the
//!   OTHER object (o, then its alias me), so this.F is untouched. n = j mod 4 cycles 0..3, 50 times each.
//!   a = F() = n+11 and the final F() is again n+11 (this.F still reads r). Return = (n+1)+(n+11)+(n+11)
//!   = 3n+23; 50 * (23+26+29+32) = 5500.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    o.F := lambda() => 7;
    var me := o;
    me.F := lambda() => 8;
    return r() + a + F();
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
