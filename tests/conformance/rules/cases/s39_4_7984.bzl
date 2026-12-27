//! case: s39_4_7984
//! doc: spec
//! section: 39.4
//! title: an enumerator of an empty array that the expression makes may be returned
//! rule: Nor does a borrowing collection that a constructor call or a copy in the expression
//!   makes, as in `return new Array<Item>(0).GetEnumerator();`
//! cites: 39.4, 29.1
//! expect: run
//! output: False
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

public class Program
  static method Empty(): owned IEnumerator<Item>
    return new Array<Item>(0).GetEnumerator();
  end Empty;

  public static method Main()
    using var e := Empty();
    Console.WriteLine(e.MoveNext());
  end Main;
end Program;
