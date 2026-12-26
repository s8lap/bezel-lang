//! case: s13_7_7812
//! doc: spec
//! section: 13.7
//! title: a public nested class of an internal class may have an internal base class
//! rule: Both rules compare effective visibility.
//! cites: 13.7, 11.6
//! expect: accept
//! issue: 11382
module Conf;

class Base
end Base;

class Host
  public class Item: Base
  end Item;
end Host;
