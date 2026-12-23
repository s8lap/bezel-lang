//! case: s13_1_0009
//! doc: spec
//! section: 13.1
//! title: an internal record of a dependency cannot be named in a type pattern
//! rule: | `internal` | Code in the same module |
//! cites: 2.8.2, 19.3
//! expect: reject
//! diagnostic: Foo
//! notes: rv-11110 probes/k_case_exh
module App;
import Lib;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var o: Object := 5;
    Console.WriteLine((case o of var f: Foo => 1, _ => 2));
    return 0;
  end Main;
end Program;
