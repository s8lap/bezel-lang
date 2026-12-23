// A record over a temporary is stored in a local Array and read in a later statement.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Program
  public static method Main(): int
    using var xs := new Array<Pair>();
    xs.Add(new Pair(new Item(), 1));
    Console.WriteLine("after");
    Console.WriteLine(xs[0].It.N);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
