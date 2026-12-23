// The same with the record in a local: K5.1 rejects the transfer today.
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
  public static async method Main(): Task
    var i := new Item();
    var p := new Pair(i, 1);
    using var t := Domain.Spawn(W, move i);
    Console.WriteLine(p.It.N);
    await t;
  end Main;
end Program;
