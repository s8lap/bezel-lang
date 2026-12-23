// A class with a null-source record field, built over a local and returned.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Holder
  private _p: Pair2 := new Pair2(null);
  private _n: int;
  public constructor(log: Item) _n := log.N; end constructor;
  public method N(): int => _n;
end Holder;
record Pair2(It: Item?);
class Program
  static method Make(): owned Holder
    using var log := new Item();
    return new Holder(log);
  end Make;
  public static method Main(): int
    using var h := Make();
    Console.WriteLine(h.N());
    return 0;
  end Main;
end Program;
