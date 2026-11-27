//! case: s28_9_9950
//! doc: spec
//! section: 28.9
//! title: a closure produced three call levels deep and used directly or through a local, 200x
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 27.5, 27.6
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9525 review (r43-rev-m222-9525, probe p05). Mk3()()() yields the
//!   innermost closure and Mk3()() the middle one; each intermediate function value is an unnamed
//!   closure that is finished with once its call returns. f(2) is 6 and g()(1) is 3, 9 per iteration,
//!   1800 in all.
module Conf;

public class Program
  static method Mk3(): () -> () -> (int) -> int =>
    lambda(): () -> (int) -> int =>
      lambda(): (int) -> int => lambda(x: int) => x * 3;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var f := Mk3()()();
      var g := Mk3()();
      t := t + f(2) + g()(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
