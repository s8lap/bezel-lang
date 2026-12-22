//! case: s15_4_0031
//! doc: spec
//! section: 15.4
//! title: AddRange from a query over a fresh owning collection is a fresh-store error
//! rule: or a frame carrying one ... (`ws.AddRange(LoadAll().Where(p))`), place borrows its K8 boundary kills
//! cites: 15.4, 28.11, 28.3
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
