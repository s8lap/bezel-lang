//! case: l6_8_7902
//! doc: stdlib
//! section: 6.8
//! title: a zero-parameter entry lambda with an arg binds no Spawn row
//! rule: public static method Spawn<A>(entry: (A) -> (), arg: A): owned Task
//! cites: 30.14
//! expect: reject
//! diagnostic: entry lambda takes
//! issue: 10205
module Conf;

import System.Threading;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(lambda() => 0, 5);
    Console.WriteLine(await t);
  end Main;
end Program;
