// A record over a temporary is passed to a constructor that keeps its part.
module M;
import System;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Child
  private _it: Item;
  public constructor(p: Pair) _it := p.It; end constructor;
  public method N(): int => _it.N;
end Child;
class Program
  public static method Main(): int
    using var c := new Child(new Pair(new Item(), 1));
    Console.WriteLine(c.N());
    return 0;
  end Main;
end Program;
