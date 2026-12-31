//! case: s31_2_7982
//! doc: spec
//! section: 31.2
//! title: a task is pending in a `catch` that a statement before its `await` may reach
//! rule: the ownership rules treat every statement of the protected block as a possible throw point for every arm and for the `finally`
//! cites: 31.2, 39.2, 30.1
//! expect: reject
//! diagnostic: task
//! issue: 11633
module Conf;

import System.Threading.Tasks;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Program
  static async method Show(a: Item): Task
    await Task.Delay(1);
    Console.WriteLine(a.N);
  end Show;

  static async method Run(): Task
    var a := new Item(1);
    using var t := Show(a);
    var n := 0;
    try
      n := 1;
      await t;
    catch var e: InvalidOperationException =>
      Console.WriteLine("caught");
    end try;
    Console.WriteLine(Eat(move a) + n);
  end Run;

  static method Eat(owned x: Item): int => x.N;

  public static method Main()
    Run().Wait();
  end Main;
end Program;
