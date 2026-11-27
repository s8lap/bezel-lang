//! case: s27_9984
//! doc: spec
//! section: 27
//! title: a function-typed field holding a named static method hands the caller a fresh closure per call
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9632 review (r43-rev-c135-9632, probe p6_named_fn). A field of
//!   type `() -> (int) -> int` is called and the returned function value is used by the caller.
//!   Printed total and no crash only. mk is Program.Make, which returns x*7: 1400.
module Conf;

public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := Program.Make;
  end constructor;
end Box;
public class Program
  public static method Make(): (int) -> int
    return lambda(x: int) => x * 7;
  end Make;
  public static method Main(): int
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      var g := b.mk();
      t := t + g(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
