// A local borrow of an object's field value; another member takes the value out, and it is sent away. No value type and no store is involved.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Doc
  private owned _it: Item? := new Item();
  public method Peek(): Item => _it!;
  public method Take(): owned Item? => move _it;
end Doc;
class Program
  static method W(owned i: Item) i.Dispose(); end W;
  public static async method Main(): Task
    using var d := new Doc();
    var p := d.Peek();
    var i := d.Take();
    if i is not null then
      using var t := Domain.Spawn(W, move i);
      await t;
      Console.WriteLine(p.N);
    end if;
  end Main;
end Program;
