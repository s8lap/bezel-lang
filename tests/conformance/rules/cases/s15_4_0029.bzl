//! case: s15_4_0029
//! doc: spec
//! section: 15.4
//! title: UnionWith from a fresh owning set is a fresh-store error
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
  public static method LoadSet(): owned OwningSet<Item>
    var r := new OwningSet<Item>();
    r.Add(new Item());
    return r;
  end LoadSet;

  public static method Main()
    var s: Set<Item> := [];
    s.UnionWith(LoadSet());
    Console.WriteLine(s.Count);
  end Main;
end Program;
