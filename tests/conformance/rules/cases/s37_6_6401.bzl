//! case: s37_6_6401
//! doc: spec
//! section: 37.6
//! title: a field read of a new object may not be bound to a variable
//! rule: A temporary is an admissible borrow source only within its boundary; a borrow or frame that
//!   would escape it is rejected, never lifetime-extended
//! cites: 36.4, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 7402
module Conf;

public class Item
  public N: int := 7;
end Item;

public class Box
  public owned Inner: Item := new Item();
end Box;

public class Program
  public static method Main()
    var item := new Box().Inner;
    Console.WriteLine(item.N);
  end Main;
end Program;
