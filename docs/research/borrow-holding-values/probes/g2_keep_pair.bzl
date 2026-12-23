// The same body at a record that borrows: rejected where it is named.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Keep<T>
  private _last: T;
  public constructor(a: T) _last := a; end constructor;
  public method Put(a: T) => _last := a;
  public method Get(): T => _last;
end Keep;
class Program
  public static method Main(): int
    using var i := new Item();
    using var k := new Keep<Pair>(new Pair(i, 1));
    k.Put(new Pair(i, 2));
    Console.WriteLine(k.Get().K);
    return 0;
  end Main;
end Program;
