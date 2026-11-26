//! case: s27_1_1_9905
//! doc: spec
//! section: 27.1.1
//! title: an if expression joining two function values of identical signature selects the chosen function
//! rule: A function-typed value may be used where a different function type is expected under one narrow
//!   variance rule; everything else requires an exact match
//! cites: 20, 5.1
//! expect: run
//! stdout: 103
//! notes: Harvested from the #9474 review (r43-rev-m191-9474, probe identical). Admitting twin of the
//!   function-type join rejects.
module Conf;

import System;

public class Program
  public static method Main(): int
    var a: (int) -> int := lambda(x: int): int => x + 100;
    var b: (int) -> int := lambda(x: int): int => x + 200;
    var k := 0;
    var c := (if k = 0 then a else b);
    Console.WriteLine(c(3));
    return 0;
  end Main;
end Program;
