//! case: s13_7_7808
//! doc: spec
//! section: 13.7
//! title: a public constructor of a public class may not take an internal type
//! rule: It covers the parameters of constructors and operators, the positional fields of a record
//!   and the payload fields of a choice in the same way.
//! cites: 13.7
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

class Color
end Color;

public class Garage
  public constructor(c: Color)
  end constructor;
end Garage;
