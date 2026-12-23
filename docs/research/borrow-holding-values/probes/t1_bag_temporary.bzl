// A record over a temporary, consumed in the same full expression.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
record Bag(Items: Array<int>);
class Program
  static method Make(): owned Array<int>
    var a := new Array<int>();
    a.Add(1); a.Add(2);
    return a;
  end Make;
  static method Sum(b: Bag): int => b.Items[0] + b.Items[1];
  public static method Main(): int
    Console.WriteLine(Sum(new Bag(Make())));
    return 0;
  end Main;
end Program;
