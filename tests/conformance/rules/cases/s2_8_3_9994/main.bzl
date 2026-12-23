//! case: s2_8_3_9994
//! doc: spec
//! section: 2.8.3
//! title: function types naming two same-named records stay distinct across modules
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! output: 8
//!   4
//! notes: rv-11110 probes/b_functype
module App;
import Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    Console.WriteLine(H.M(lambda(b: LibB.Tx) => new LibA.Tx(int(b.X) + b.S.Length)));
    using var h := new H();
    Console.WriteLine(h.F(null));
    return 0;
  end Main;
end Program;
