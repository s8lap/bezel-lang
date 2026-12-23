//! case: s2_8_3_9984
//! doc: spec
//! section: 2.8.3
//! title: an imported generic class whose parameter is named JsonOptions takes its argument
//! rule: A type is identified program-wide by its declaring module name
//! cites: 2.8.3, 3.6
//! expect: run
//! output: 7
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: JsonOptions is the type parameter, bound to string; "hi".Length + 5 is 7.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
import Lib;
public class C
  public static method Main(): int
    using var b := new Lib.Bs<string>("hi");
    Console.WriteLine(b.Fn(lambda(z) => z.Length + 5));
    return 0;
  end Main;
end C;
