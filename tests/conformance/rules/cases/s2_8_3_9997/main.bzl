//! case: s2_8_3_9997
//! doc: spec
//! section: 2.8.3
//! title: a same-named class of another module does not satisfy a where constraint
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! cites: 14.2
//! expect: reject
//! diagnostic: constraint
//! notes: rv-11110 probes/n_gen_constraint_wrong
module App;
import Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
class D: LibB.Ba
end D;
public class Program
  public static method Main(): int
    using var h := new Hold<D>();
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
