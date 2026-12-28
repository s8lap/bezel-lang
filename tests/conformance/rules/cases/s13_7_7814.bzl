//! case: s13_7_7814
//! doc: spec
//! section: 13.7
//! title: an internal member of a public class may not use a protected nested type
//! rule: It may not use a `protected` type, because unrelated code in the module cannot see
//!   that type.
//! cites: 13.7, 13.1
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

public class Host
  protected class Item
  end Item;

  internal method Use(i: Item): int => 1;
end Host;
