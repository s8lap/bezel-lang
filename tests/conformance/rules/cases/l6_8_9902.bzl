//! case: l6_8_9902
//! doc: stdlib
//! section: 6.8
//! title: a class instance crosses a domain through the owned row: Mutex as an owned argument is admitted
//! rule: a class instance crosses a domain only as an owned transfer
//! cites: 6.8, 30.14
//! expect: run
//! output: 1
//! issue: 10137
module Conf;

import System.Threading;

public class Worker
  public static method Run(owned x: Mutex): int
    return 1;
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    var m := new Mutex();
    using var t := Domain.Spawn(Worker.Run, move m);
    Console.WriteLine(await t);
  end Main;
end Program;
