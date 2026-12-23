//! case: s28_3_6_0005
//! doc: spec
//! section: 28.3.6
//! title: a static class return with no parameter is rejected at the declaration
//! rule: The declaration is rejected where no plain parameter can contribute a source
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: owned
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  private static readonly _d: Item := new Item("d");
  public static method Get(): Item => _d;
end Program;
