// A class keeps a span over an array, set in its constructor.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
class Window
  private _s: ReadOnlyArraySpan<int>;
  public constructor(s: ReadOnlyArraySpan<int>) _s := s; end constructor;
  public method First(): int => _s[0];
end Window;
class Program
  public static method Main(): int
    var xs: Array<int> := [5, 6];
    using var w := new Window(xs.AsReadOnlySpan());
    Console.WriteLine(w.First());
    return 0;
  end Main;
end Program;
