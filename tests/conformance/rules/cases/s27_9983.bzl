//! case: s27_9983
//! doc: spec
//! section: 27
//! title: a function-typed field of an owned field is called while the owner is replaced mid-loop
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9632 review (r43-rev-c135-9632, probe
//!   p11_owned_field_replace). A field of type `() -> (int) -> int` is called and the returned
//!   function value is used by the caller. Printed total and no crash only. The owner's Box is
//!   replaced at i = 50; every call returns x*7 so g(1) = 7 throughout: 1400.
module Conf;

public class Box
  public mk: () -> (int) -> int;
  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;
end Box;
public class Wrap
  public owned b: Box;
  public constructor()
    b := new Box();
  end constructor;
end Wrap;
public class Program
  public static method Main(): int
    var t := 0;
    var w := new Wrap();
    for var i in 0 ..< 200 do
      var g := w.b.mk();
      t := t + g(1);
      if i = 50 then
        w.b := new Box();
      end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
