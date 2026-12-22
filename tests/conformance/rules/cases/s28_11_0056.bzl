//! case: s28_11_0056
//! doc: spec
//! section: 28.11
//! title: a bound ToArray of a fresh owning collection is rejected
//! rule: A copy of a fresh temporary's element borrows is rejected wherever it lands: into a binding, as `var a := LoadAll().ToArray()` and `new LinkedList<Item>(LoadAll())` are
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
    var a := LoadAll().ToArray();
    Console.WriteLine(a.Count);
  end Main;
end Program;
