//! case: s2_8_3_0013
//! doc: spec
//! section: 2.8.3
//! title: a generic constrained to one module Ba accepts a subclass of that Ba
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! cites: 14.2
//! expect: run
//! stdout: 1
//! notes: rv-11110 probes/n_gen_constraint_two
module App;
import Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
class D: LibA.Ba
  public override method V(): int => 7;
end D;
public class Program
  public static method Main(): int
    using var h := new Hold<D>();
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
