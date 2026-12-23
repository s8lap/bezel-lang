//! case: s28_3_6_0001
//! doc: spec
//! section: 28.3.6
//! title: a static method that returns one of its arguments lends it
//! rule: At the call the result is a borrow, never owned, whose sources are what each plain argument contributes
//! cites: 28.3.6, 28.3.5
//! expect: run
//! output: abc
//!   ab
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
    Console.WriteLine(c.Name);
    Console.WriteLine(a.Name);
  end Main;
end Program;
