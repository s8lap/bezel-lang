//! case: s13_7_7802
//! doc: spec
//! section: 13.7
//! title: a public member of a public class may not take an internal type
//! rule: A member that is visible to everyone needs types that are visible to everyone: a
//!   `public` member of a `public` class may not use an `internal` type.
//! cites: 13.7
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

class Color
end Color;

public class Garage
  public method Repaint(c: Color): int => 2;
end Garage;
