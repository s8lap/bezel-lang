//! case: s28_3_6_0010
//! doc: spec
//! section: 28.3.6
//! title: a static method may lend something reached through a parameter
//! rule: a borrow whose source is a plain parameter that can contribute, or is reached through one
//! cites: 28.3.6, 28.3.5
//! expect: run
//! output: top
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Shelf
  private owned _top: Item := new Item("top");
  public property Top: Item => _top;
end Shelf;

public class Program
  public static method TopOf(s: Shelf): Item => s.Top;
  public static method Main()
    using var s := new Shelf();
    Console.WriteLine(TopOf(s).Name);
  end Main;
end Program;
