// f2, then the Item goes to another domain while the holder is still used. 0212 stage 3 rejects the transfer.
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
  static method W(owned i: Item) end W;
  public static async method Main(): Task
    var i := new Item();
    using var h := new Holder(new Pair(i, 1));
    using var t := Domain.Spawn(W, move i);
    await t;
    Console.WriteLine(h.N());
  end Main;
end Program;
