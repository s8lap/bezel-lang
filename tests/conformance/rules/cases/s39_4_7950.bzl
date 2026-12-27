//! case: s39_4_7950
//! doc: spec
//! section: 39.4
//! title: a loop over a query on a temporary receiver is rejected
//! rule: `for var x in Make().Where(p) do` over an `owned`-returning `Make` is rejected, and
//!   the array is bound first
//! cites: 39.4, 37.6, 29.2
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
    for var x in Make().Where(lambda(i) => i.N > 1) do
      Console.WriteLine(x.N);
    end for;
  end Main;
end Program;
