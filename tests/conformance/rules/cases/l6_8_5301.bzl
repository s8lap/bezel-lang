//! case: l6_8_5301
//! doc: stdlib
//! section: 6.8
//! title: a zero-parameter static method reference is a Domain.Spawn entry that binds the no-argument row
//! rule: public static method Spawn(entry: () -> ()): owned Task;
//! cites: 30.14
//! expect: run
//! output: 42
//! issue: 10210
//! notes: Must-still-admit twin of #10210: entry arity 0 equals spawn argument count
//!   0. Green on the base and tip.
module Conf;

import System.Threading;

public class Program
  public static method Compute(): int => 42;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Compute);
    var n := await t;
    Console.WriteLine(n);
  end Main;
end Program;
