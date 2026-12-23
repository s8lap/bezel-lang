//! case: s9_7_0017
//! doc: spec
//! section: 9.7
//! title: an owned T return of an owned parameter is rejected at a borrow-bearing record substitution
//! rule: `static method Pass<T>(owned a: T): owned T => a;` is rejected at `Pass<Pair>`
//! cites: 9.7, 28.1, 28.3
//! expect: reject
//! diagnostic: owned parameter
//! issue: 5630
module Conf;

public class Item
  public constructor()
  end constructor;

  public method Size(): int => 1;
end Item;

public record Pair(Item: Item);

public class Fns
  public static method Pass<T>(owned a: T): owned T => a;
end Fns;

public class Client
  public static method Run(x: Item): int
    var q := Fns.Pass<Pair>(new Pair(x));
    return q.Item.Size();
  end Run;
end Client;
