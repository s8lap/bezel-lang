//! case: s15_4_0032
//! doc: spec
//! section: 15.4
//! title: AddRange from a bound owning collection is admitted
//! rule: bind the source first (`using var src := LoadAll(); ws.AddRange(src);`, whose scope the store rule then compares with the receiver's
//! cites: 15.4, 28.11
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
  public static method LoadAll(): owned OwningArray<Item>
    var r := new OwningArray<Item>();
    r.Add(new Item());
    return r;
  end LoadAll;

  public static method Main()
    using var src := LoadAll();
    var a: Array<Item> := [];
    a.AddRange(src);
    Console.WriteLine(a.Count);
  end Main;
end Program;
