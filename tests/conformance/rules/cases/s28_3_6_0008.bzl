//! case: s28_3_6_0008
//! doc: spec
//! section: 28.3.6
//! title: a static method that lends may not return an owned parameter
//! rule: A fresh owned value, and a borrow of a local, of an `owned` parameter or of a temporary, is rejected at the return
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: `b`
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Second(a: Item, owned b: Item): Item => b;
end Program;
