// A record read out of a local Array and returned; its source is the caller's parameter. Admitted today.
module M;
import System;
class Item
  public N: int := 7;
end Item;
record Pair(It: Item, K: int);
class Program
  static method Last<T>(xs: Array<T>): T => xs[0];
  static method N(i: Item): int
    using var xs := new Array<Pair>();
    xs.Add(new Pair(i, 1));
    var p := xs[0];
    return p.It.N;
  end N;
  public static method Main(): int
    using var i := new Item();
    var p: Pair := new Pair(i, 0);
    do
      using var xs := new Array<Pair>();
      xs.Add(new Pair(i, 1));
      p := xs[0];
    end;
    Console.WriteLine(p.It.N + p.K + N(i));
    return 0;
  end Main;
end Program;
