// c1 as two parallel arrays, the form the present rules leave.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Queue
  private owned _n: Array<Item> := new Array<Item>();
  private owned _k: Array<int> := new Array<int>();
  public method Push(i: Item, k: int)
    _n.Add(i);
    _k.Add(k);
  end Push;
  public method Top(): int => _n[0].N + _k[0];
end Queue;
class Program
  public static method Main(): int
    using var i := new Item();
    using var q := new Queue();
    q.Push(i, 3);
    Console.WriteLine(q.Top());
    return 0;
  end Main;
end Program;
