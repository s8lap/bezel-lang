//! case: s39_4_7982
//! doc: spec
//! section: 39.4
//! title: a query on a fresh object of a user's class with object elements may not be returned
//! rule: A result that holds a collection or an object, directly or through a query, may not
//!   leave the body where its elements are of a class or interface type that is not
//!   runtime-managed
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

public class Shelf: IEnumerable<Item>
  private owned _items: OwningArray<Item> := [new Item(1), new Item(2)];

  public method GetEnumerator(): owned IEnumerator<Item> => _items.GetEnumerator();
end Shelf;

public class Program
  static method Kept(): IEnumerable<Item> => new Shelf().Where(lambda(i) => i.N > 1);

  public static method Main()
    using var q := Kept();
    Console.WriteLine(q.Count());
  end Main;
end Program;
