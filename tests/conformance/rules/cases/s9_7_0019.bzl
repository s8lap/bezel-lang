//! case: s9_7_0019
//! doc: spec
//! section: 9.7
//! title: a where T: value identity is admitted at a borrow-bearing record substitution
//! rule: Over `record Pair(Item: Item)`, `static method Id<T>(a: T): T where T: value => a;` is
//!   admitted at `Id<Pair>`, its result carrying what the argument carries
//! cites: 9.7, 28.3
//! expect: accept
//! issue: 5630
module Conf;

public class Item
  public constructor()
  end constructor;

  public method Size(): int => 1;
end Item;

public record Pair(Item: Item);

public class Fns
  public static method Id<T>(a: T): T where T: value => a;
end Fns;

public class Client
  public static method Run(x: Item): int
    var q := Fns.Id<Pair>(new Pair(x));
    return q.Item.Size();
  end Run;
end Client;
