// x1 with the borrow in a local record, read while the other domain runs; what it prints varies.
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
    var b := d.Peek();
    var p := new Pair(b, 1);
    var i := d.Take();
    if i is not null then
      using var t := Domain.Spawn(W, move i);
      Console.WriteLine(p.It.N);          // while the other domain may be disposing it
      await t;
    end if;
  end Main;
end Program;
