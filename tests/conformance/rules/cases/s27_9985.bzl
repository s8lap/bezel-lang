//! case: s27_9985
//! doc: spec
//! section: 27
//! title: a method returning the result of calling its function-typed field passes the closure to the caller
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9632 review (r43-rev-c135-9632, probe p5a). A field of type
//!   `() -> (int) -> int` is called and the returned function value is used by the caller. Printed
//!   total and no crash only. B() is `return mk()`; g(1) = 7: 1400.
module Conf;

public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
  public method B(): (int) -> int
    return mk();
  end B;
end Box;
public class Program
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      var g := b.B();
      t := t + g(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
