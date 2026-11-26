//! case: s27_1_1_9903
//! doc: spec
//! section: 27.1.1
//! title: an if expression joining a one-parameter function with a two-parameter function has no common type
//! rule: a value is never usable at a function type with a different number of parameter slots
//! cites: 20, 5.1
//! expect: reject
//! diagnostic: no common type
//! notes: Harvested from the #9474 review (r43-rev-m191-9474, probe arity). Section 20: the two branches must
//!   have a common type, and an arm converts into the other only if section 27.1.1 allows the
//!   function-typed value there. Arity is not a variance question, so the rule is the
//!   equal-parameter-count preamble of 27.1.1.
module Conf;

import System;

public class Program
  public static method Main(): int
    var a: (int) -> int := lambda(x: int): int => x;
    var b: (int, int) -> int := lambda(x: int, y: int): int => x + y;
    var k := 1;
    var c := (if k = 0 then a else b);
    return 0;
  end Main;
end Program;
