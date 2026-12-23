// f1 with the record written out as its parts: a plain class field and an int.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Holder
  private _it: Item;
  private _k: int;
  public constructor(p: Pair) _it := p.It; _k := p.K; end constructor;
  public method N(): int => _it.N + _k;
end Holder;
class Program
  public static method Main(): int
    using var i := new Item();
    using var h := new Holder(new Pair(i, 1));
    Console.WriteLine(h.N());
    return 0;
  end Main;
end Program;
