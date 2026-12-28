//! case: s13_7_7804
//! doc: spec
//! section: 13.7
//! title: a member of an internal interface may use an internal type
//! rule: A member that is visible in its module only may use `internal` types. A `public`
//!   member of an `internal` class is such a member.
//! cites: 13.7, 13.3
//! expect: accept
//! issue: 11382
module Conf;

class Color
end Color;

interface IPaint
  method Paint(c: Color): int;
end IPaint;
