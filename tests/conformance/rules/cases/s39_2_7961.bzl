//! case: s39_2_7961
//! doc: spec
//! section: 39.2
//! title: a call on a number that is read from an object may consume the object
//! rule: so `x.Id.Show(move x)` over an `int` property `Id` is accepted
//! cites: 39.2, 9.4, 26.1
//! expect: run
//! output: disposed 3
//!   6
//! issue: 11617
module Conf;

public class Item
  public property N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public extension int
  public method Show(owned o: Item): int => this + o.N;
end extension;

public class Program
  public static method Main()
    var x := new Item(3);
    Console.WriteLine(x.N.Show(move x));
  end Main;
end Program;
