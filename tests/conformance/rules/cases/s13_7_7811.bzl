//! case: s13_7_7811
//! doc: spec
//! section: 13.7
//! title: a protected member of an internal class may use an internal type
//! rule: A type is at least as visible as a member when all code that can see the member can
//!   see the type
//! cites: 13.7, 13.1
//! expect: accept
//! issue: 11382
module Conf;

class Color
end Color;

class Car
  protected method Paint(c: Color): int => 1;
end Car;
