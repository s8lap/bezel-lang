//! case: l6_8_5304
//! doc: stdlib
//! section: 6.8
//! title: the unqualified spelling of a static method reference is the same Spawn entry as the qualified one
//! rule: public static method Spawn(entry: () -> ()): owned Task;
//! cites: 30.14
//! expect: run
//! output: 42
//! issue: 10210
//! notes: Bare `Compute` inside the declaring class denotes the same method. Green
//!   on the base and tip.
module Conf;

import System.Threading;

public class Program
  public static method Compute(): int => 42;

  public static async method Main(): Task
    using var t := Domain.Spawn(Compute);
    var n := await t;
    Console.WriteLine(n);
  end Main;
end Program;
