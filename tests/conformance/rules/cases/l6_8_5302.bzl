//! case: l6_8_5302
//! doc: stdlib
//! section: 6.8
//! title: a one-parameter static method reference with its matching arg binds the plain arg row
//! rule: public static method Spawn<A>(entry: (A) -> (), arg: A): owned Task where
//!   A: sendable, notnull;
//! cites: 30.14
//! expect: run
//! output: 42
//! issue: 10210
//! notes: Entry arity 1 equals spawn argument count 1; Compute(n) returns its
//!   argument. Green on the base and tip.
module Conf;

import System.Threading;

public class Program
  public static method Compute(n: int): int => n;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Compute, 42);
    var n := await t;
    Console.WriteLine(n);
  end Main;
end Program;
