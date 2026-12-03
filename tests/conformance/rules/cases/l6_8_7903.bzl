//! case: l6_8_7903
//! doc: stdlib
//! section: 6.8
//! title: a one-parameter entry lambda with two args binds no Spawn row (each row takes at most one arg)
//! rule: public static method Spawn<A, R>(entry: (A) -> R, arg: A): owned Task<R>
//! cites: 30.14
//! expect: reject
//! diagnostic: entry lambda takes
//! issue: 10205
module Conf;

import System.Threading;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(lambda(n: int) => n, 1, 2);
    Console.WriteLine(await t);
  end Main;
end Program;
