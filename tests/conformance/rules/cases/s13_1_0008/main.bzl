//! case: s13_1_0008
//! doc: spec
//! section: 13.1
//! title: an internal class of a dependency cannot be named as a base class
//! rule: | `internal` | Code in the same module |
//! cites: 2.8.2
//! expect: reject
//! diagnostic: Hc
//! notes: rv-11110 probes/k_base
module App;
import Lib;
import System;
import System.Collections.Generic;
class D: Hc
end D;
public class Program
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
