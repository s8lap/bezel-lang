//! case: s28_9_9953
//! doc: spec
//! section: 28.9
//! title: a closure obtained by a call is released once when a later argument throws, 200x
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 27.5, 27.6
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9525 review (r43-rev-m222-9525, probe p13). In t + f(Boom()), f is the
//!   closure returned by Mk2()(), and Boom throws before f is called. Each of the 200 attempts is
//!   caught and adds 1, so the program prints 200 without a crash, the closure being released exactly
//!   once on the exception path.
module Conf;

public class Program
  static method Mk2(): () -> (int) -> int => lambda(): (int) -> int => lambda(x: int) => x * 3;
  static method Boom(): int
    throw new InvalidOperationException("x");
  end Boom;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      try
        var f := Mk2()();
        t := t + f(Boom());
      catch
        InvalidOperationException => do t := t + 1; end,
      end try;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
