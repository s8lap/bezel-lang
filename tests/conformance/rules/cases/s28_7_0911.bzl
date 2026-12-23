//! case: s28_7_0911
//! doc: spec
//! section: 28.7
//! title: an out owned slot is reassigned after the last use of a borrow of its value
//! rule: An `owned` parameter is frozen alike, and so is the callee's slot of an `out owned`
//!   parameter
//! cites: 28.7, 28.3.9, 22.3
//! expect: run
//! output: a
//!   b
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Make(out owned r: Item)
    r := new Item("a");
    var b := r;
    Console.WriteLine(b.Name);
    r := new Item("b");
  end Make;

  public static method Main()
    Make(out using var r);
    Console.WriteLine(r.Name);
  end Main;
end Program;
