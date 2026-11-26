//! case: s27_1_1_9902
//! doc: spec
//! section: 27.1.1
//! title: an if expression joining (int?) -> int with (int) -> int has no common type
//! rule: `int` to `int?` wraps the value ([§7.2](#sec-nullable-value-types)) and stays invariant with every
//!   other value-typed slot
//! cites: 20, 5.1
//! expect: reject
//! diagnostic: no common type
//! notes: Harvested from the #9474 review (r43-rev-m191-9474, probe s5_param_intn_vs_int). Section 20: the two
//!   branches must have a common type, and an arm converts into the other only if section 27.1.1 allows
//!   the function-typed value there.
module Conf;

import System;

public class Program
  public static method Main(): int
    var a: (int?) -> int := lambda(p: int?): int => 1;
    var b: (int) -> int := lambda(p: int): int => 2;
    var k := 1;
    var c := (if k = 0 then a else b);
    return 0;
  end Main;
end Program;
