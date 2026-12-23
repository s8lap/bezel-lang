//! case: s17_15_0011
//! doc: spec
//! section: 17.15
//! title: a `using var` over an atom whose body is a named owned local is rejected
//! rule: A binding atom (§17.15) is examined by its body in the same way: `using var y := (var
//!   n := 1; a);` is rejected.
//! cites: 17.15, 37.4
//! expect: reject
//! diagnostic: using var
//! issue: 11263
module Conf;

public class Item
  destructor
    Console.WriteLine("dtor");
  end destructor;

  public Size: int := 4;
end Item;

public class Program
  public static method Main()
    var a := new Item();
    using var y := (var n := 1; a);
    Console.WriteLine("end");
  end Main;
end Program;
