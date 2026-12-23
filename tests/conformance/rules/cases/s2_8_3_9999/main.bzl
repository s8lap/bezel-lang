//! case: s2_8_3_9999
//! doc: spec
//! section: 2.8.3
//! title: a module named Foo is usable beside an internal type Foo of another library
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! stdout: 477
//! notes: rv-11110 probes/k_module_named_type
module App;
import Lib;
import Foo;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var b := new Foo.Bar(4);
    using var h := new H();
    Console.WriteLine($"{b.X}{h.Z}");
    return 0;
  end Main;
end Program;
