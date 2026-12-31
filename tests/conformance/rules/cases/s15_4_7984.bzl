//! case: s15_4_7984
//! doc: spec
//! section: 15.4
//! title: a frame that a call returns over a literal may not outlive a temporary behind it
//! rule: and so does a frame that the call returns
//! cites: 15.4, 39.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11635
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Cell
  public owned F: Item := new Item(3);
end Cell;

public class Program
  static method Each(xs: Array<Item>): IEnumerable<Item>
    for var x in xs do
      yield return x;
    end;
  end Each;

  public static method Main()
    using var q := Each([new Cell().F]);
    for var x in q do
      Console.WriteLine(x.N);
    end;
  end Main;
end Program;
