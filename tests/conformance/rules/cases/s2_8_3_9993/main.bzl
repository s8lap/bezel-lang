//! case: s2_8_3_9993
//! doc: spec
//! section: 2.8.3
//! title: a class derives from a same-named class of another module and both bodies run
//! rule: A type is identified program-wide by its declaring module name, its
//!   qualified type name
//! expect: run
//! stdout: 3B2A11
//! notes: rv-11110 probes/b_base_same_name
module App;
import LibB;
import System;
import System.Collections.Generic;
class D: Tx
  public K: int := 3;
end D;
public class Program
  public static method Main(): int
    using var d := new D();
    Console.WriteLine($"{d.K}{d.V()}{d.N}");
    return 0;
  end Main;
end Program;
