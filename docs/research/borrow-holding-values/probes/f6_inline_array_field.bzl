// A class keeps borrows in an inline array field; a slot is filled from a plain parameter.
module M;
import System;
class Item
  public N: int := 7;
end Item;
class Basket
  private _items: [2]Item?;
  public method Put(i: Item) => _items[0] := i;
  public method N(): int => _items[0]!.N;
end Basket;
class Program
  public static method Main(): int
    using var i := new Item();
    using var b := new Basket();
    b.Put(i);
    Console.WriteLine(b.N());
    return 0;
  end Main;
end Program;
