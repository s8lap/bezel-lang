//! case: s17_15_0013
//! doc: spec
//! section: 17.15
//! title: a named owned local as an atom's body is a borrow in a plain binding
//! rule: One of class or interface type is an unmarked read, and so a borrow of the binding.
//! cites: 17.15, 36.4
//! expect: run
//! output: 9
//!   dtor
module Conf;

public class Item
  destructor
    Console.WriteLine("dtor");
  end destructor;

  public Size: int := 4;
end Item;

public class Program
  public static method Main()
    using var o := new Item();
    var x := (var z := 1; o);
    x.Size := 9;
    Console.WriteLine(o.Size);
  end Main;
end Program;
