//! case: l6_8_7905
//! doc: stdlib
//! section: 6.8
//! title: a one-parameter entry lambda with its matching arg binds the (A) -> R row and receives the arg
//! rule: public static method Spawn<A, R>(entry: (A) -> R, arg: A): owned Task<R>
//! cites: 30.14
//! expect: run
//! stdout: 10
module Conf;

import System.Threading;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(lambda(n: int) => n * 2, 5);
    Console.WriteLine(await t);
  end Main;
end Program;
