//! case: s39_4_7987
//! doc: spec
//! section: 39.4
//! title: an element of a query over a fresh borrowing array may not outlive the query
//! rule: A borrow of an element is checked against the result, as one that is read from a named
//!   collection is checked against the collection
//! cites: 39.4, 36.4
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
  public static method Main()
    using var a := new Item(1);
    using var xs: Array<Item> := [a];
    var best := a;
    do
      using var q := xs.ToArray().Where(lambda(i) => i.N > 0);
      best := q.First();
    end;
    Console.WriteLine(best.N);
  end Main;
end Program;
