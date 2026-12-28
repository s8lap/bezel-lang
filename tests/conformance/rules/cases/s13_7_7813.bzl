//! case: s13_7_7813
//! doc: spec
//! section: 13.7
//! title: a protected nested class of a public class may not have an internal base class
//! rule: Both rules compare effective visibility.
//! cites: 13.7, 11.6
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

class Base
end Base;

public class Host
  protected class Item: Base
  end Item;
end Host;
