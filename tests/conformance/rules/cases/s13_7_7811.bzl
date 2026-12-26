//! case: s13_7_7811
//! doc: spec
//! section: 13.7
//! title: a protected member of an internal class may use an internal type
//! rule: A `protected` member of an `internal` class is visible to the derived classes in its
//!   module only, and may use both `internal` types and the `protected` types that those
//!   classes can see.
//! cites: 13.7, 13.1
//! expect: accept
//! issue: 11382
module Conf;

class Color
end Color;

class Car
  protected method Paint(c: Color): int => 1;
end Car;
