// A move of an element between slots of one local Array of records.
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
    using var i := new Item();
    var h := new Array<Pair>();
    h.Add(new Pair(i, 1));
    h.Add(new Pair(i, 2));
    var last := h[1];
    h[1] := h[0];
    h[0] := last;
    Console.WriteLine(h[0].K);
    return 0;
  end Main;
end Program;
