//! case: s27_9980
//! doc: spec
//! section: 27
//! title: a function-typed field reassigned between calls hands the caller the right closure each time
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 40805
//! notes: Harvested from the #9632 review (r43-rev-c135-9632, probe p3_reassigned_field). A
//!   field of type `() -> (int) -> int` is called and the returned function value is used by the
//!   caller. Printed total and no crash only. i = 0: 7 + 3 = 10; i >= 1: g is the previous
//!   x*3+(i-1), g2 = x*3+i: 5+2i. Total 10 + 995 + 39800 = 40805.
module Conf;

public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      var g := b.mk();
      b.mk := lambda(): (int) -> int => lambda(x: int) => x * 3 + i;
      var g2 := b.mk();
      t := t + g(1) + g2(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
