// A local Array of records, admitted today, is passed to an async method; its source is disposed while the task runs.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Program
  static async method Show(xs: Array<Pair>): Task
    await Task.Delay(20);
    Console.WriteLine(xs[0].It.N);
  end Show;
  public static async method Main(): Task
    var i := new Item();
    var xs := new Array<Pair>();
    xs.Add(new Pair(i, 1));
    using var t := Show(xs);
    i.Dispose();
    await t;
  end Main;
end Program;
