//! case: l6_8_7901
//! doc: stdlib
//! section: 6.8
//! title: a one-parameter entry lambda with no arg binds no Spawn row
//! rule: public static method Spawn(entry: () -> ()): owned Task;
//! cites: 30.14
//! expect: reject
//! diagnostic: entry lambda takes
//! issue: 10205
module Conf;

import System.Threading;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(lambda(n: int) => 0);
    Console.WriteLine(await t);
  end Main;
end Program;
