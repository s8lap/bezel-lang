//! case: l6_8_7906
//! doc: stdlib
//! section: 6.8
//! title: a static method reference with one parameter binds the row taking the matching arg
//! rule: public static method Spawn<A, R>(entry: (A) -> R, arg: A): owned Task<R>
//! cites: 30.14
//! expect: run
//! stdout: 8
module Conf;

import System.Threading;

public class W
  public static method Run(a: int): int
    return a * 2;
  end Run;
end W;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(W.Run, 4);
    Console.WriteLine(await t);
  end Main;
end Program;
