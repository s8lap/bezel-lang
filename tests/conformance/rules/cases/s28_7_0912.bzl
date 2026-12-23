//! case: s28_7_0912
//! doc: spec
//! section: 28.7
//! title: an out owned slot of a lambda may not be reassigned while a borrow of its value is live
//! rule: An `owned` parameter is frozen alike, and so is the callee's slot of an `out owned`
//!   parameter
//! cites: 28.7, 28.3.9, 27.1
//! expect: reject
//! diagnostic: `r`
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Main()
    var g: (out owned Item) -> () := lambda(out owned r: Item) => do
      r := new Item("a");
      var b := r;
      r := new Item("b");
      Console.WriteLine(b.Name);
    end;
    g(out using var z);
  end Main;
end Program;
