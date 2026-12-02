//! case: l6_8_9901
//! doc: stdlib
//! section: 6.8
//! title: an alias of Mutex at a plain arg row is the class Mutex and is rejected
//! rule: a plain `arg: A` row and a plain `R` result row admit no class type
//!   other than `string` and `Type`
//! cites: 6.8, 27.8, 30.14
//! expect: reject
//! diagnostic: owned
//! issue: 10137
module Conf;

import System.Threading;

type MA := Mutex;

public class Worker
  public static method Run(x: MA): int
    return 1;
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(Worker.Run, new Mutex());
    Console.WriteLine(await t);
  end Main;
end Program;
