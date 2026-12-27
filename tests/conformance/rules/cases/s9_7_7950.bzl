//! case: s9_7_7950
//! doc: spec
//! section: 9.7
//! title: a record built from a fresh object in an argument position is rejected
//! rule: so the construction is rejected wherever it stands, an argument position included
//! cites: 9.7, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11614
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

public record Pair(A: Item, B: int);

public class Program
  public static method Show(p: Pair): int => p.A.N + p.B;

  public static method Main()
    Console.WriteLine(Show(new Pair(new Item(4), 5)));
  end Main;
end Program;
