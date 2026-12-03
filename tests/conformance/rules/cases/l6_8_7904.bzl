//! case: l6_8_7904
//! doc: stdlib
//! section: 6.8
//! title: a zero-parameter entry lambda binds Spawn<R>(entry: () -> R) and the awaited result is its value
//! rule: public static method Spawn<R>(entry: () -> R): owned Task<R>
//! cites: 30.14
//! expect: run
//! stdout: 3
module Conf;

import System.Threading;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(lambda() => 3);
    Console.WriteLine(await t);
  end Main;
end Program;
