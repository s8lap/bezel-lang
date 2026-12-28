//! case: s13_7_7801
//! doc: spec
//! section: 13.7
//! title: a public member of an internal class may take an internal type
//! rule: A member that is visible in its module only may use `internal` types. A `public`
//!   member of an `internal` class is such a member.
//! cites: 13.7, 13.1
//! expect: accept
//! issue: 11382
module Conf;

class Color
end Color;

class Car
  public method Paint(c: Color): int => 1;
end Car;
