//! case: s28_9_9949
//! doc: spec
//! section: 28.9
//! title: a closure returned by calling a closure-returning call, in expression and block bodies, 200x
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 27.5, 27.6
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9525 review (r43-rev-m222-9525, probe p01). Mk2()() calls the outer
//!   closure and yields the inner one, which R and R2 return in an expression body and a block body.
//!   Each returned function value is a heap closure that the caller owns the use of: f(1) is 3 and g(2)
//!   is 6, 9 per iteration, 1800 in all.
module Conf;

public class Program
  static method Mk2(): () -> (int) -> int => lambda(): (int) -> int => lambda(x: int) => x * 3;
  static method R(): (int) -> int => Mk2()();

  static method R2(): (int) -> int
    return Mk2()();
  end R2;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var f := R();
      var g := R2();
      t := t + f(1) + g(2);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
