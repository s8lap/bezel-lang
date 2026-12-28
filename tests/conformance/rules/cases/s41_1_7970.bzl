//! case: s41_1_7970
//! doc: spec
//! section: 41.1
//! title: an array of a local's elements may not leave inside a query
//! rule: for a result that a query or an enumerator takes over, §39.4, where that one lands
//! cites: 41.1, 39.4
//! expect: reject
//! diagnostic: borrow
//! issue: 11616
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

public class Program
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  static method Kept(): IEnumerable<Item>
    using var all := Make();
    return all.ToArray().Where(lambda(i) => i.N > 1);
  end Kept;

  public static method Main()
    using var q := Kept();
    Console.WriteLine(q.Count());
  end Main;
end Program;
