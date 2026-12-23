//! case: s2_8_3_9996
//! doc: spec
//! section: 2.8.3
//! title: a catch of one module Ex class does not take the other module Ex class
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! output: Aa1
//!   Bb2
//!   mk
//! notes: rv-11110 probes/b_exc_two
module App;
import Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    for var i in 0..1 do
      try
        H.T(i = 0);
      catch var e: LibB.Ex =>
        Console.WriteLine($"B{e.Message}{e.C}");
      catch var e: LibA.Ex =>
        Console.WriteLine($"A{e.Message}{e.C}");
      end try;
    end for;
    using var m := H.Mk();
    var x: Exception := m;
    Console.WriteLine(x.Message);
    return 0;
  end Main;
end Program;
