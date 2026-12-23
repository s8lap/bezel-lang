// t4 with the temporary passed directly.
module M;
import System;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Child
  private _it: Item;
  public constructor(i: Item) _it := i; end constructor;
  public method N(): int => _it.N;
end Child;
class Program
  public static method Main(): int
    using var c := new Child(new Item());
    Console.WriteLine(c.N());
    return 0;
  end Main;
end Program;
