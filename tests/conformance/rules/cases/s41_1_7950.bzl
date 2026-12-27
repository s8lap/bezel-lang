//! case: s41_1_7950
//! doc: spec
//! section: 41.1
//! title: a borrow read from a local collection may not be returned
//! rule: the borrow may not outlive the collection that it was read from
//! cites: 41.1, 36.4
//! expect: reject
//! diagnostic: xs
//! issue: 11623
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

public class Holder
  private owned _a: Item := new Item(1);

  public method First(): Item
    using var xs: Array<Item> := [_a];
    return xs[0];
  end First;
end Holder;
