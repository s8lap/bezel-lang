//! case: l4_19_9911
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray<int> crosses back as an owned result of Domain.Spawn
//! rule: `FrozenArray<T>` is sendable
//! cites: 6.8, 30.14
//! expect: run
//! output: 7
//! issue: 10115
module Conf;

import System.Collections;
import System.Threading;

public class Worker
  public static method Run(n: int): owned FrozenArray<int>
    var a := new Array<int>();
    a.Add(n);
    return FrozenArray<int>.From(a);
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(Worker.Run, 7);
    using var z := await t;
    Console.WriteLine(z[0]);
  end Main;
end Program;
