//! case: s39_4_7956
//! doc: spec
//! section: 39.4
//! title: a loop over a collection borrowed from a temporary is rejected
//! rule: So is a loop over a plain borrow of a temporary, `for var x in new Cell().Items do`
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

public class Crate
  public owned Items: OwningArray<Item> := [new Item(1)];
end Crate;

public class Program
  public static method Main()
    for var x in new Crate().Items do
      Console.WriteLine(x.N);
    end for;
  end Main;
end Program;
