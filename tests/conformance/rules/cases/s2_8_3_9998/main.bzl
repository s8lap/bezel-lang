//! case: s2_8_3_9998
//! doc: spec
//! section: 2.8.3
//! title: an internal type of one library does not collide with a public type of another
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! stdout: two477
//! notes: rv-11110 probes/k_two_mod_shadow
module App;
import Lib;
import Lib2;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var f := new Foo("two");
    using var h := new H();
    Console.WriteLine($"{f.Q}{Hc.St()}{h.Z}");
    return 0;
  end Main;
end Program;
