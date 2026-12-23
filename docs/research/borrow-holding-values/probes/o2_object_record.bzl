// o1 at a record: the conversion to Object is rejected today.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Program
  static async method Log(o: Object): Task
    await Task.Delay(30);
    Console.WriteLine(o.ToString());
  end Log;
  static method Fire(o: Object) => Task.FireAndForget(Log(o));
  public static async method Main(): Task
    var i := new Item();
    Fire(new Pair(i, 1));
    await Task.Delay(80);
  end Main;
end Program;
