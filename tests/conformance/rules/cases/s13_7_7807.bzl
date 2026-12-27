//! case: s13_7_7807
//! doc: spec
//! section: 13.7
//! title: a positional field of a public record may not have an internal type
//! rule: It covers the parameters of constructors and operators, the positional fields of a record
//!   and the payload fields of a choice in the same way.
//! cites: 13.7, 9.1
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

record Point(X: int, Y: int);
public record Line(From: Point, To: Point);
