//! case: s28_11_0057
//! doc: spec
//! section: 28.11
//! title: storing an element read from a fresh owning collection is rejected
//! rule: A temporary is an admissible borrow source only within its boundary; a borrow or frame that would escape it is rejected
//! cites: 28.11, 28.3
//! expect: reject
//! diagnostic: boundary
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
    var a: Array<Item> := [];
    a.Add(LoadAll()[0]);
    Console.WriteLine(a.Count);
  end Main;
end Program;
