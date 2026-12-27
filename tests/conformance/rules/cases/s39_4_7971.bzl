//! case: s39_4_7971
//! doc: spec
//! section: 39.4
//! title: a query over a fresh owning array may not be stored in a field
//! rule: A `return`, a `yield return`, a store into a field, a collection or a captured
//!   variable, and a move into an `owned` parameter are rejected
//! cites: 39.4, 37.6
//! expect: reject
//! diagnostic: query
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

public class Desk
  private owned _q: IEnumerable<Item>;

  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];

  public constructor()
    _q := Make().Where(lambda(i) => i.N > 1);
  end constructor;
end Desk;
