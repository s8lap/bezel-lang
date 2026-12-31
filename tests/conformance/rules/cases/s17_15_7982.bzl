//! case: s17_15_7982
//! doc: spec
//! section: 17.15
//! title: a borrow of a temporary inside a clause may not outlive the statement
//! rule: belongs to the full expression that the atom stands in, and lives to its end
//! cites: 17.15, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11634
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
    var q := (var i := new Cell().F; i);
    Console.WriteLine(q.N);
  end Main;
end Program;
