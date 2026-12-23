//! case: s28_3_6_0007
//! doc: spec
//! section: 28.3.6
//! title: a static method without `owned` may not return a new object
//! rule: A fresh owned value, and a borrow of a local, of an `owned` parameter or of a temporary, is rejected at the return
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: owned
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Copy(a: Item): Item => new Item(a.Name);
end Program;
