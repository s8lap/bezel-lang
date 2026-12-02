//! case: l4_19_9909
//! doc: stdlib
//! section: 4.19
//! title: a FrozenArray<int> crosses a domain boundary through the owned arg row
//! rule: `FrozenArray<T>` is sendable
//! cites: 6.8, 30.14
//! expect: run
//! output: 7
//! issue: 10115
module Conf;

import System.Collections;
import System.Threading;

public class Worker
  public static method Run(owned z: FrozenArray<int>): int
    return z[0];
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    var a := new Array<int>();
    a.Add(7);
    var z := FrozenArray<int>.From(a);
    using var t := Domain.Spawn(Worker.Run, move z);
    Console.WriteLine(await t);
  end Main;
end Program;
