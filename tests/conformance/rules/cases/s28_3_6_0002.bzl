//! case: s28_3_6_0002
//! doc: spec
//! section: 28.3.6
//! title: the result of a static method that lends may not be disposed
//! rule: At the call the result is a borrow, never owned, whose sources are what each plain argument contributes
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: `c`
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Longer(a: Item, b: Item): Item
    return (if a.Name.Length > b.Name.Length then a else b);
  end Longer;

  public static method Main()
    using var a := new Item("ab");
    using var b := new Item("abc");
    var c := Longer(a, b);
    c.Dispose();
  end Main;
end Program;
