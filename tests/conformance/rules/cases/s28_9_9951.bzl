//! case: s28_9_9951
//! doc: spec
//! section: 28.9
//! title: a closure obtained through a getter that returns a stored closure-returning field, 200x
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 27.5, 27.6
//! expect: run
//! stdout: 1407
//! notes: Harvested from the #9525 review (r43-rev-m222-9525, probe p07). The field mk holds a closure
//!   that builds a new closure; GetMk returns the stored function value and the caller calls it, 200
//!   times, and once more at the end. The stored closure stays valid after every call, so each f(1) is
//!   7: 200 * 7 + 7 = 1407.
module Conf;

public class Box
  public mk: () -> (int) -> int;

  public constructor()
    mk := lambda(): (int) -> int => lambda(x: int) => x * 7;
  end constructor;

  public method GetMk(): () -> (int) -> int => this.mk;
end Box;

public class Program
  public static method Main()
    var t := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      var f := b.GetMk()();
      t := t + f(1);
    end for;
    Console.WriteLine(t + b.GetMk()()(1));
  end Main;
end Program;
