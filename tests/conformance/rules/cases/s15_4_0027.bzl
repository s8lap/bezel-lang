//! case: s15_4_0027
//! doc: spec
//! section: 15.4
//! title: a fresh class value as the fill constructor's argument is a fresh-store error
//! rule: a fresh unbound owned temporary of class type ... in a store position of a borrowing-family collection is a compile error at the store site: the `fill` argument of `Array<T>(size, fill)`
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
  public static method Main()
    var a := new Array<Item>(3, new Item());
    Console.WriteLine(a.Count);
  end Main;
end Program;
