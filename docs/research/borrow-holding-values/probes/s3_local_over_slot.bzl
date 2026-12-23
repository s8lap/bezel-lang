// A local record over the value of an owned field; a member then replaces the field (K5.6 for a local).
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Doc
  private owned _it: Item := new Item();
  public method Renew() => _it := new Item();
  public method View(): Pair => new Pair(_it, 1);
end Doc;
class Program
  public static method Main(): int
    using var d := new Doc();
    var p := d.View();
    Console.WriteLine(p.It.N);
    d.Renew();
    Console.WriteLine(p.It.N);
    return 0;
  end Main;
end Program;
