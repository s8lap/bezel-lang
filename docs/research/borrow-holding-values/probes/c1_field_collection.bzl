// A priority queue keeps records over nodes it does not own.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Queue
  private owned _h: Array<Pair> := new Array<Pair>();
  public method Push(i: Item, k: int)
    _h.Add(new Pair(i, k));
  end Push;
  public method Top(): int => _h[0].It.N;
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
