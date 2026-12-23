//! case: s2_8_3_9995
//! doc: spec
//! section: 2.8.3
//! title: nested types at the same enclosing path in two modules are two types
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! stdout: 45b
//! notes: rv-11110 probes/b_nested_same_path
module App;
import Lib;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    Console.WriteLine($"{H.A().X}{H.B().X}{H.TB(H.B())}");
    return 0;
  end Main;
end Program;
