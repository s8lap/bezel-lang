//! case: l6_8_9900
//! doc: stdlib
//! section: 6.8
//! title: a built-in class Mutex at a plain arg row of Domain.Spawn is rejected
//! rule: a plain `arg: A` row and a plain `R` result row admit no class type
//!   other than `string` and `Type`
//! cites: 6.8, 30.14
//! expect: reject
//! diagnostic: owned
//! issue: 10137
module Conf;

import System.Threading;

public class Worker
  public static method Run(x: Mutex): int
    return 1;
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(Worker.Run, new Mutex());
    Console.WriteLine(await t);
  end Main;
end Program;
