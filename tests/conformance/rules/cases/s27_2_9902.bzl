//! case: s27_2_9902
//! doc: spec
//! section: 27.2
//! title: a parenthesized list of a function type and another type is not a type
//! rule: "(" FunctionType ")"
//! cites: 27.2, A.5
//! expect: reject
//! diagnostic: expected
//! notes: Harvested from the #9599 review (r43-rev-m244-9599, g8.bzl). `((int) -> bool, int)` is a tuple-like
//!   spelling; Appendix A.5 has no tuple type and the parenthesized alternative holds exactly one
//!   FunctionType. Accepting twin: s27_2_9900.
module Conf;

public class Program
  public static method Main(): int
    var f: ((int) -> bool, int) := 3;
    return 0;
  end Main;
end Program;
