//! case: s2_8_3_9987
//! doc: spec
//! section: 2.8.3
//! title: a collection returned by an imported method and bound with var answers ?.Count
//! rule: may freely use values of any public type reachable through A's public surface
//! cites: 2.8.3, 7.3
//! expect: run
//! output: 3\n3
//! issue: 11123
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: Arr returns [1, 2, 3], so both reads are 3.
module Conf;
import Lib;
import System;
public class Program
  public static method Main(): int
    using var a := H.Arr();
    var n := a?.Count ?? 0;
    Console.WriteLine(n);
    Console.WriteLine(a.Count);
    return 0;
  end Main;
end Program;
