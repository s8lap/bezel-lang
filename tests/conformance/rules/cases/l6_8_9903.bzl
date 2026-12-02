//! case: l6_8_9903
//! doc: stdlib
//! section: 6.8
//! title: a FrozenArray argument at a plain arg row of Domain.Spawn is rejected as a class
//! rule: a plain `arg: A` row and a plain `R` result row admit no class type
//!   other than `string` and `Type`
//! cites: 6.8, 4.19, 30.14
//! expect: reject
//! diagnostic: owned
//! issue: 10137
module Conf;

import System.Collections;
import System.Threading;

public class Worker
  public static method Run(z: FrozenArray<int>): int
    return z[0];
  end Run;
end Worker;

public class Program
  public static async method Main(): Task
    var a := new Array<int>();
    a.Add(7);
    using var t := Domain.Spawn(Worker.Run, FrozenArray<int>.From(a));
    Console.WriteLine(await t);
  end Main;
end Program;
