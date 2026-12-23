// A class keeps a record that borrows an Item, set in its constructor.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Holder
  private _p: Pair;
  public constructor(p: Pair) _p := p; end constructor;
  public method N(): int => _p.It.N + _p.K;
end Holder;
class Program
  public static method Main(): int
    using var i := new Item();
    using var h := new Holder(new Pair(i, 1));
    Console.WriteLine(h.N());
    return 0;
  end Main;
end Program;
