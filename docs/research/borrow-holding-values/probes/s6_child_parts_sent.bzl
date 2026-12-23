// s5, but the field value is taken out and sent to another domain: no flag stands behind this one.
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
  private owned _it: Item? := new Item();
  private owned _c: Child?;
  public method Open() => _c := new Child(new Pair(_it!, 1));
  public method Take(): owned Item? => move _it;
  public method N(): int => _c!.N();
end Doc;
class Program
  static method W(owned i: Item) i.Dispose(); end W;
  public static async method Main(): Task
    using var d := new Doc();
    d.Open();
    var i := d.Take();
    if i is not null then
      using var t := Domain.Spawn(W, move i);
      Console.WriteLine(d.N());
      await t;
    end if;
  end Main;
end Program;
