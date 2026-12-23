//! case: s2_8_3_9991
//! doc: spec
//! section: 2.8.3
//! title: same-named interfaces of two modules are two interfaces on one class
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! stdout: 122TrueTrue
//! notes: rv-11110 probes/b_iface_two
module App;
import Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    using var k := new K();
    var a: LibA.Ik := k;
    var b: LibB.Ik := k;
    var o: Object := k;
    Console.WriteLine($"{a.A()}{b.B()}2{o is LibA.Ik}{o is LibB.Ik}");
    return 0;
  end Main;
end Program;
