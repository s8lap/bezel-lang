//! case: s15_4_0031
//! doc: spec
//! section: 15.4
//! title: AddRange from a query over a fresh owning collection is a fresh-store error
//! rule: or a frame that holds one (§39.4 *Queries over a fresh value*,
//!   `ws.AddRange(LoadAll().Where(p))`)
//! cites: 15.4, 39.4, 41.1
//! expect: reject
//! diagnostic: §15.4 fresh-store error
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
    a.AddRange(LoadAll().Where(lambda(x: Item) => true));
    Console.WriteLine(a.Count);
  end Main;
end Program;
