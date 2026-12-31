//! case: s17_15_7983
//! doc: spec
//! section: 17.15
//! title: a temporary in the body of an atom ends before the owned binding that it borrows
//! rule: One that is produced after an earlier clause has bound an owned production is excepted
//! cites: 17.15, 37.6
//! expect: run
//! output: probe sees 5
//!   disposed 5
//!   5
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

public class Probe
  private _of: Item;

  public constructor(of: Item)
    _of := of;
  end constructor;

  public method Get(): int => _of.N;

  destructor
    Console.WriteLine($"probe sees {_of.N}");
  end destructor;
end Probe;

public class Program
  public static method Main()
    Console.WriteLine((var i := new Item(5); new Probe(i).Get()));
  end Main;
end Program;
