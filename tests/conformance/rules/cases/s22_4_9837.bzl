//! case: s22_4_9837
//! doc: spec
//! section: 22.4
//! title: an out owned result received through a function value is disposed at scope end
//! rule: against `out owned`, an owned local under the standard owned-local discharge rules
//! cites: 22.4, 28.3
//! expect: run
//! output: x
//!   drop
//! issue: 10891
//! notes: Harvested from the rv-9984 review (probe i11).
module Conf;
public class Item
  destructor
    Console.WriteLine("drop");
  end destructor;
end Item;
public class Program
  public static method Main(): int
    var g := lambda(out owned x: Item) => do x := new Item(); end;
    g(out var r);
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
