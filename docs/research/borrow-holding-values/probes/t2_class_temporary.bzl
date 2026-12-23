// t1 with a class in place of the record.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Bag(items: Array<int>)
  public method Sum(): int => items[0] + items[1];
end Bag;
class Program
  public static method Main(): int
    Console.WriteLine(new Bag([1, 2]).Sum());
    return 0;
  end Main;
end Program;
