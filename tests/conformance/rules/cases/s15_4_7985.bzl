//! case: s15_4_7985
//! doc: spec
//! section: 15.4
//! title: a record that would keep a literal argument over a temporary is rejected
//! rule: A record keeps what it is constructed from, so §9.7 rejects a temporary there
//! cites: 15.4, 9.7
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

public record Rec(Xs: Array<Item>);

public class Program
  static method Show(r: Rec): int => r.Xs[0].N;

  public static method Main()
    Console.WriteLine(Show(new Rec([new Cell().F])));
  end Main;
end Program;
