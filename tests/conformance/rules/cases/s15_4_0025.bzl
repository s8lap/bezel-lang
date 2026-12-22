//! case: s15_4_0025
//! doc: spec
//! section: 15.4
//! title: AddRange from a fresh owning collection is a fresh-store error
//! rule: A bulk copy from a collection argument whose placed values are sourced at a fresh unbound owned temporary of the call's own full expression is the same error
//! cites: 15.4, 28.11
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
    a.AddRange(LoadAll());
    Console.WriteLine(a.Count);
  end Main;
end Program;
