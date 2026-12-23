//! case: s17_15_0010
//! doc: spec
//! section: 17.15
//! title: a named owned local as an atom's body is not returned under an `owned` return type
//! rule: One of class or interface type is an unmarked read, and so a borrow of the binding.
//! cites: 17.15, 36.4
//! expect: reject
//! diagnostic: borrow
module Conf;

public class Item
  destructor
    Console.WriteLine("dtor");
  end destructor;

  public Size: int := 4;
end Item;

public static class Make
  public static method One(): owned Item
    var o := new Item();
    return (var z := 1; o);
  end One;
end Make;

public class Program
  public static method Main()
    using var i := Make.One();
  end Main;
end Program;
