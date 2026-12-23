// A class keeps a span over a buffer it owns.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Doc
  private owned _buf: OwningBuffer<int>;
  private _view: Span<int>;
  public constructor(n: int)
    _buf := new OwningBuffer<int>(n);
    _view := _buf.AsSpan();
  end constructor;
  public method First(): int => _view[0];
end Doc;
class Program
  public static method Main(): int
    using var d := new Doc(3);
    Console.WriteLine(d.First());
    return 0;
  end Main;
end Program;
