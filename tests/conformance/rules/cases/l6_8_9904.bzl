//! case: l6_8_9904
//! doc: stdlib
//! section: 6.8
//! title: a Shared handle at a plain Spawn arg row is a class and is rejected
//! rule: A `Shared<T>` handle is a class and takes the `owned` row too
//! cites: 6.8, 30.14
//! expect: reject
//! diagnostic: owned
//! issue: 10137
module Conf;

import System.Collections;
import System.Threading;

public class Worker
  public static method Run(s: Shared<FrozenArray<int>>): int
    return 1;
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    var a := new Array<int>();
    a.Add(7);
    using var s := new Shared<FrozenArray<int>>(FrozenArray<int>.From(a));
    using var t := Domain.Spawn(Worker.Run, s.Clone());
    Console.WriteLine(await t);
  end Main;
end Program;
