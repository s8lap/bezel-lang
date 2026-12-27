//! case: s9_7_6401
//! doc: spec
//! section: 9.7
//! title: a record over a temporary is rejected as the argument of a collection's Add
//! rule: A borrow-bearing record may not be constructed from a temporary bound to one of its borrow-carrying fields.
//! cites: 9.7, 41.1
//! expect: reject
//! diagnostic: temporary
module Conf;
import System.Collections.Generic;

public class Item
  public N: int := 7;
  destructor N := -99; end destructor;
end Item;

public record Pair(It: Item, K: int);

public class Program
  public static method Main()
    using var pairs := new Array<Pair>();
    pairs.Add(new Pair(new Item(), 1));
    Console.WriteLine(pairs[0].It.N);
  end Main;
end Program;
