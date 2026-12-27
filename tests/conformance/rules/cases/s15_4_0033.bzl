//! case: s15_4_0033
//! doc: spec
//! section: 15.4
//! title: AddRange from a fresh array over a class with a destructor is admitted
//! rule: What a bulk copy takes from any other fresh borrowing-family
//!   temporary is sourced where its elements came from
//! cites: 15.4, 41.1
//! expect: run
//! stdout: 1
//!   item disposed
//! issue: 7426
module Conf;

public class Item
  public Tag: int := 7;
  public constructor()
  end constructor;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;

public class Program
  public static method Pass(w: Item): owned Array<Item>
    var r: Array<Item> := [];
    r.Add(w);
    return r;
  end Pass;

  public static method Main()
    using var w := new Item();
    var a: Array<Item> := [];
    a.AddRange(Pass(w));
    Console.WriteLine(a.Count);
  end Main;
end Program;
