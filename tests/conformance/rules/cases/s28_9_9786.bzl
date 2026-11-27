//! case: s28_9_9786
//! doc: spec
//! section: 28.9
//! title: a closure-returning chain and a fresh closure-returning call are passed as arguments
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.1
//! expect: run
//! stdout: 4800
//! notes: Harvested from the #9553 review (r43-rev-c160-9553, probe a23_issue_chain_and_nested).
//!   Mk2()() is a closure returned by a closure returned by a call; Apply(Mk2()(), 5) = 5 * 3 =
//!   15. Two(P, Mk(2, 3)) = P(1) + Mk(2, 3)(2) = 2 + (2 * 2 + 3) = 9. Per iteration 24, 200
//!   iterations 4800.
module Conf;

public class Program
  public static method Mk2(): () -> (int) -> int => lambda(): (int) -> int => lambda(x: int) => x * 3;

  public static method P(x: int): int => x + 1;

  public static method Mk(a: int, b: int): (int) -> int => lambda(x: int) => x * a + b;

  public static method Apply(g: (int) -> int, v: int): int => g(v);

  public static method Two(a: (int) -> int, b: (int) -> int): int => a(1) + b(2);

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Apply(Program.Mk2()(), 5);
      t := t + Program.Two(Program.P, Program.Mk(2, 3));
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
