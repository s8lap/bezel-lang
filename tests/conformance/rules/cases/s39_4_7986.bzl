//! case: s39_4_7986
//! doc: spec
//! section: 39.4
//! title: an array that is moved into a query may not leave with it
//! rule: A result that holds a collection or an object, directly or through a query, may not
//!   leave the body where its elements are of a class or interface type that is not
//!   runtime-managed
//! cites: 39.4, 41.1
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

public class Program
  static method Kept(a: Item): IEnumerable<Item>
    var xs := new Array<Item>();
    xs.Add(a);
    return (move xs).Where(lambda(i) => i.N > 0);
  end Kept;

  public static method Main()
    using var a := new Item(1);
    using var q := Kept(a);
    Console.WriteLine(q.Count());
  end Main;
end Program;
