//! case: s7_7_7986
//! doc: spec
//! section: 7.7
//! title: `??=` over a non-nullable field leaves the owned local as it was
//! rule: Over a target of non-nullable type nothing is ever stored, and `y` keeps its state
//! cites: 7.7, 6.6
//! expect: run
//! output: 4
//!   disposed 4
//!   disposed 3
//! issue: 11644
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

public class Cell
  public owned F: Item := new Item(3);
end Cell;

public class Program
  public static method Main()
    using var k := new Cell();
    var y := new Item(4);
    k.F ??= y;
    Console.WriteLine(y.N);
  end Main;
end Program;
