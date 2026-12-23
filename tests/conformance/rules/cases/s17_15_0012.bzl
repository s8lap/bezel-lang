//! case: s17_15_0012
//! doc: spec
//! section: 17.15
//! title: an owned producer as an atom's body is stored in an `owned` field and disposed once
//! rule: An owned producer as the body stays owned.
//! cites: 17.15, 36.4
//! expect: run
//! output: dtor
//!   end
//!   dtor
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
    h.Held := new Item();
    h.Held := (var z := 1; new Item());
    Console.WriteLine("end");
  end Main;
end Program;
