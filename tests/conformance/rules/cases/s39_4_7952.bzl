//! case: s39_4_7952
//! doc: spec
//! section: 39.4
//! title: a query on a temporary receiver may not be bound to a name
//! rule: Where the frame outlives the expression — bound to a name
//! cites: 39.4, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11616
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Program
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  public static method Main()
    var q := Make().Where(lambda(i) => i.N > 1);
    Console.WriteLine(q.Count());
  end Main;
end Program;
