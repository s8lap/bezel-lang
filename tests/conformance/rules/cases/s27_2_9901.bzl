//! case: s27_2_9901
//! doc: spec
//! section: 27.2
//! title: a parenthesized plain type is not a type
//! rule: "(" FunctionType ")"
//! cites: 27.2, A.5
//! expect: reject
//! diagnostic: expected
//! notes: Harvested from the #9599 review (r43-rev-m244-9599, g7.bzl). Appendix A.5's only parenthesized
//!   alternatives are `"(" FunctionType ")"` and the unit `"(" ")"`; `(int)` is neither, so it is not a type.
//!   Accepting twin: s27_2_9900.
module Conf;

public class Program
  public static method Main(): int
    var f: (int) := 3;
    return 0;
  end Main;
end Program;
