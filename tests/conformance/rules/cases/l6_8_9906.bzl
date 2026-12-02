//! case: l6_8_9906
//! doc: stdlib
//! section: 6.8
//! title: a choice over sendable payloads is a value type and crosses a plain arg row
//! rule: At those positions a `notnull` argument is a sendable value type
//! cites: 6.8, 30.14, 35.12
//! expect: run
//! output: 1
//! issue: 10137
module Conf;

import System.Threading;

public class Worker
  public static method Run(x: Result<int, string>): int
    return 1;
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(Worker.Run, Result<int, string>.Ok(1));
    Console.WriteLine(await t);
  end Main;
end Program;
