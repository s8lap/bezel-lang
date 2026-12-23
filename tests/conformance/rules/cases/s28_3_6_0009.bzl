//! case: s28_3_6_0009
//! doc: spec
//! section: 28.3.6
//! title: a static method that lends may return static storage
//! rule: or static storage, which is a bare read of a static field or static property
//! cites: 28.3.6, 28.3.5
//! expect: accept
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  private static readonly _d: Item := new Item("d");
  public static method Or(a: Item?): Item
    if a <> null then return a; end if;
    return _d;
  end Or;
end Program;
