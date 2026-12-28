//! case: s23_3_7951
//! doc: spec
//! section: 23.3
//! title: a property with one accessor that has no body is rejected
//! rule: Everywhere else it is a compile error, also where only one of the accessors is written
//!   so.
//! cites: 23.3, 12.5
//! expect: reject
//! diagnostic: body
//! issue: 11434
module Conf;

public class Meter
  private _v: int := 1;

  public property Value: int
    get => _v;
    set;
  end Value;
end Meter;
