//! case: s27_1_1_9900
//! doc: spec
//! section: 27.1.1
//! title: an if expression joining () -> int with () -> long has no common type
//! rule: No numeric widening, boxing, or other representation-changing conversion applies to a slot of an
//!   already-constructed function value
//! cites: 20, 5.1
//! expect: reject
//! diagnostic: no common type
//! notes: Harvested from the #9474 review (r43-rev-m191-9474, probe s6_ret_int_vs_long). Section 20: the two
//!   branches must have a common type, and an arm converts into the other only if section 27.1.1 allows
//!   the function-typed value there.
module Conf;

import System;

public class Program
  public static method Main(): int
    var a: () -> int := lambda(): int => 1;
    var b: () -> long := lambda(): long => 2;
    var k := 1;
    var c := (if k = 0 then a else b);
    return 0;
  end Main;
end Program;
