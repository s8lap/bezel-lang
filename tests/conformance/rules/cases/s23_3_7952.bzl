//! case: s23_3_7952
//! doc: spec
//! section: 23.3
//! title: a property without `abstract` in an abstract class needs accessor bodies
//! rule: Everywhere else it is a compile error, also where only one of the accessors is written
//!   so.
//! cites: 23.3, 12.5
//! expect: reject
//! diagnostic: body
//! issue: 11434
module Conf;

public abstract class Meter
  public property Value: int
    get;
    set;
  end Value;
end Meter;
