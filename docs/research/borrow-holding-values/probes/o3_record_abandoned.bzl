// o1 at the record type itself: the async parameter is rejected.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Program
  static async method Log(p: Pair): Task
    await Task.Delay(30);
    Console.WriteLine(p.K);
  end Log;
  public static async method Main(): Task
    var i := new Item();
    Task.FireAndForget(Log(new Pair(i, 1)));
    await Task.Delay(80);
  end Main;
end Program;
