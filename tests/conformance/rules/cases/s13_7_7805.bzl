//! case: s13_7_7805
//! doc: spec
//! section: 13.7
//! title: a member of a public interface may not use an internal type
//! rule: A member that is visible to everyone needs types that are visible to everyone: a
//!   `public` member of a `public` class may not use an `internal` type.
//! cites: 13.7, 13.3
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

class Color
end Color;

public interface IPaint
  method Paint(c: Color): int;
end IPaint;
