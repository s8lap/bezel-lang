//! case: s28_3_6_0016
//! doc: spec
//! section: 28.3.6
//! title: a plain parameter of an instance method may not be returned
//! rule: An instance or extension method may not return one, since its callers count the receiver alone
//! cites: 28.3.8, 28.3.6
//! expect: reject
//! diagnostic: `a`
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Picker
  public method Pick(a: Item): Item => a;
end Picker;
