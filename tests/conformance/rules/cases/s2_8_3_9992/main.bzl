//! case: s2_8_3_9992
//! doc: spec
//! section: 2.8.3
//! title: extension blocks on two same-named records bind to their own record
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! stdout: A1Bz
//! notes: rv-11110 probes/b_ext_two
module App;
import LibA;
import LibB;
import LibE;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var a := new LibA.Tx(1);
    var b := new LibB.Tx(2, "z");
    Console.WriteLine(a.Who() + b.Who());
    return 0;
  end Main;
end Program;
