// An argument at a bare T, at a record that borrows: admitted today, no store.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Program
  static method Same<T>(a: T): T => a;
  public static method Main(): int
    using var i := new Item();
    var p := Same(new Pair(i, 1));
    Console.WriteLine(p.It.N);
    return 0;
  end Main;
end Program;
