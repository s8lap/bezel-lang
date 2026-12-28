//! case: s13_7_7815
//! doc: spec
//! section: 13.7
//! title: an internal type as a type argument in the signature of a public member is rejected
//! rule: Every type appearing in a member's signature must be at least as visible as the
//!   member.
//! cites: 13.7
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

class Color
end Color;

public class Garage
  public method Count(c: Array<Color>): int => c.Count;
end Garage;
