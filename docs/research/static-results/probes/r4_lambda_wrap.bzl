module M;
import System;
class Item
  public method N(): int => 7;
end Item;
record Pair(Item: Item);
class Program
  public static method Main(): int
    using var x := new Item();
    var wrap: (Item) -> Pair := lambda(i: Item) => new Pair(i);
    var r := wrap(x);
    Console.WriteLine(r.Item.N());
    return 0;
  end Main;
end Program;
