// s3 with a span: a local span over an owned buffer that a member then replaces.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Doc
  private owned _buf: OwningBuffer<int> := new OwningBuffer<int>(3);
  public method Renew() => _buf := new OwningBuffer<int>(3);
  public method View(): Span<int> => _buf.AsSpan();
end Doc;
class Program
  public static method Main(): int
    using var d := new Doc();
    var s := d.View();
    Console.WriteLine(s[0]);
    d.Renew();
    Console.WriteLine(s[0]);
    return 0;
  end Main;
end Program;
