module M;
import System;
class Item
  public method N(): int => 7;
end Item;
record Pair(Item: Item);
static class P
  public static method Wrap(i: Item): Pair => new Pair(i);
end P;
class Program
  public static method Main(): int
    using var x := new Item();
    var r := P.Wrap(x);
    Console.WriteLine(r.Item.N());
    return 0;
  end Main;
end Program;
