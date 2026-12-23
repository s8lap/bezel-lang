// An owned child that keeps the parts of a record over another owned field: admitted today; the field is then replaced.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Child
  private _it: Item;
  private _k: int;
  public constructor(p: Pair) _it := p.It; _k := p.K; end constructor;
  public method N(): int => _it.N + _k;
end Child;
class Doc
  private owned _it: Item := new Item();
  private owned _c: Child?;
  public method Open() => _c := new Child(new Pair(_it, 1));
  public method Renew() => _it := new Item();
  public method N(): int => _c!.N();
end Doc;
class Program
  public static method Main(): int
    using var d := new Doc();
    d.Open();
    Console.WriteLine(d.N());
    d.Renew();
    Console.WriteLine(d.N());
    return 0;
  end Main;
end Program;
