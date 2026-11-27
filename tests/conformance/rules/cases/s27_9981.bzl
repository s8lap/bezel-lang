//! case: s27_9981
//! doc: spec
//! section: 27
//! title: a method that calls a function-typed field, replaces the field, and calls it again
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 1204
//! notes: Harvested from the #9632 review (r43-rev-c135-9632, probe
//!   p3b_field_replaced_during_call). A field of type `() -> (int) -> int` is called and the
//!   returned function value is used by the caller. Printed total and no crash only. First call: g
//!   = x*7 -> 7, g2 = x*3 -> 3: 10; later calls g = x*3 -> 3 and g2 = 3: 6. 10 + 199*6 = 1204.
module Conf;

public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
  public method Swap(): int
    var g := mk();
    mk := lambda(): (int) -> int => lambda(x: int) => x * 3;
    var g2 := mk();
    return g(1) + g2(1);
  end Swap;
end Box;
public class Program
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      t := t + b.Swap();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
