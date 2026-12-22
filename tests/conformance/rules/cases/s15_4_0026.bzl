//! case: s15_4_0026
//! doc: spec
//! section: 15.4
//! title: ArraySpan.Fill with a fresh class value is a fresh-store error
//! rule: a fresh unbound owned temporary of class type ... in a store position of a borrowing-family collection is a compile error at the store site: `ArraySpan<T>.Fill`'s value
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
    using var w := new Item();
    var a: Array<Item> := [];
    a.Add(w);
    var sp := a.AsSpan();
    sp.Fill(new Item());
    Console.WriteLine(a.Count);
  end Main;
end Program;
