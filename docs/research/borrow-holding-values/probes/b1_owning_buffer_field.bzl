// A class fills an OwningBuffer of records from its constructor's parameter; the source ends first.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Ring
  private owned _s: OwningBuffer<Pair>;
  public constructor(p: Pair) _s := new OwningBuffer<Pair>(2, lambda(i) => p); end constructor;
  public method Top(): int => _s[0].It.N;
end Ring;
class Program
  public static method Main(): int
    var r: Ring? := null;
    do
      using var i := new Item();
      r := new Ring(new Pair(i, 1));
    end;
    Console.WriteLine(r!.Top());
    return 0;
  end Main;
end Program;
