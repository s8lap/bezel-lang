//! case: s13_7_7803
//! doc: spec
//! section: 13.7
//! title: a public property of a public class may not have an internal type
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
  public property Paint: Color? := null;
end Garage;
