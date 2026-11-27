//! case: s27_9982
//! doc: spec
//! section: 27
//! title: a function-typed field of a borrowed parameter is called through two locals, both results used
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 4200
//! notes: Harvested from the #9632 review (r43-rev-c135-9632, probe p4_borrowed). A field of
//!   type `() -> (int) -> int` is called and the returned function value is used by the caller.
//!   Printed total and no crash only. g(1) + h(2) = 7 + 14 = 21 per call: 4200.
module Conf;

public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
end Box;
public class Program
  public static method Use(b: Box): int
    var g := b.mk();
    var h := b.mk();
    return g(1) + h(2);
  end Use;
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      t := t + Use(b);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
