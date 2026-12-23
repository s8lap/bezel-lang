//! case: s28_3_6_0003
//! doc: spec
//! section: 28.3.6
//! title: a lent result may not outlive an argument it may come from
//! rule: At the call the result is a borrow, never owned, whose sources are what each plain argument contributes
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: `b`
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
    var c := a;
    do
      using var b := new Item("abc");
      c := Longer(a, b);
    end;
    Console.WriteLine(c.Name);
  end Main;
end Program;
