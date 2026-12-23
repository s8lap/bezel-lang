module M;
import System;
class Item
  public method N(): int => 7;
end Item;
record Two(A: Item, B: Item);
extension Item
  public method With(o: Item): Two => new Two(this, o);
end;
class Program
  public static method Main(): int
    using var x := new Item();
    using var y := new Item();
    var t := x.With(y);
    Console.WriteLine(t.B.N());
    return 0;
  end Main;
end Program;
