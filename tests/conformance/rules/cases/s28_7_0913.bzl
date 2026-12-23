//! case: s28_7_0913
//! doc: spec
//! section: 28.7
//! title: an out owned array slot may not be reassigned while a borrow of an element is live
//! rule: An `owned` parameter is frozen alike, and so is the callee's slot of an `out owned`
//!   parameter
//! cites: 28.7, 28.3.9, 15.3
//! expect: reject
//! diagnostic: `r`
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Make(out owned r: [2 owned]Item?)
    r := [new Item("a"), null];
    var s := r[0];
    r := [new Item("b"), null];
    Console.WriteLine(s!.Name);
  end Make;

  public static method Main()
    Make(out var r);
    Console.WriteLine(r[0]!.Name);
  end Main;
end Program;
