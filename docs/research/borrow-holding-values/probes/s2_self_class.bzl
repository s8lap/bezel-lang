// The class-typed form of s1, a borrow of an owned field, admitted today; another member then replaces the field.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Doc
  private owned _it: Item;
  private _v: Item;
  public constructor() _it := new Item(); _v := _it; end constructor;
  public method Renew() => _it := new Item();
  public method N(): int => _v.N;
end Doc;
class Program
  public static method Main(): int
    using var d := new Doc();
    Console.WriteLine(d.N());
    d.Renew();
    Console.WriteLine(d.N());
    return 0;
  end Main;
end Program;
