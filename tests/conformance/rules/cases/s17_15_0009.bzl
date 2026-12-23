//! case: s17_15_0009
//! doc: spec
//! section: 17.15
//! title: a named owned local as an atom's body does not transfer into an `owned` field
//! rule: One of class or interface type is an unmarked read, and so a borrow of the binding.
//! cites: 17.15, 36.4
//! expect: reject
//! diagnostic: borrow
//! issue: 11263
module Conf;

public class Item
  destructor
    Console.WriteLine("dtor");
  end destructor;

  public Size: int := 4;
end Item;

public class Holder
  public owned Held: Item?;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    var o := new Item();
    h.Held := (var z := 1; o);
  end Main;
end Program;
