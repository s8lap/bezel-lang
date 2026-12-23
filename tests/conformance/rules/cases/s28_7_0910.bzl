//! case: s28_7_0910
//! doc: spec
//! section: 28.7
//! title: an out owned slot may not be reassigned while a borrow of its value is live
//! rule: An `owned` parameter is frozen alike, and so is the callee's slot of an `out owned`
//!   parameter
//! cites: 28.7, 28.3.9, 22.3
//! expect: reject
//! diagnostic: `r`
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Make(out owned r: Item)
    r := new Item("a");
    var b := r;
    r := new Item("b");
    Console.WriteLine(b.Name);
  end Make;

  public static method Main()
    Make(out using var r);
    Console.WriteLine(r.Name);
  end Main;
end Program;
