// A synchronous callee hands its plain Object parameter to a task it abandons; the caller then sends the Item away.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Program
  static method W(owned i: Item) end W;
  static async method Log(o: Object): Task
    await Task.Delay(30);
    if o is Item then Console.WriteLine(o.N); end if;
  end Log;
  static method Fire(o: Object) => Task.FireAndForget(Log(o));
  public static async method Main(): Task
    var i := new Item();
    Fire(i);
    using var t := Domain.Spawn(W, move i);
    await t;
    await Task.Delay(80);
  end Main;
end Program;
