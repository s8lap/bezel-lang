//! case: s23_3_7950
//! doc: spec
//! section: 23.3
//! title: a property of a concrete class whose accessors have no body is rejected
//! rule: Everywhere else it is a compile error, also where only one of the accessors is written
//!   so.
//! cites: 23.3, 12.5
//! expect: reject
//! diagnostic: body
//! issue: 11434
module Conf;

public class Meter
  public property Value: int
    get;
    set;
  end Value;
end Meter;
