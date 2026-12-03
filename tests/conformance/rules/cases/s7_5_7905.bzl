//! case: s7_5_7905
//! doc: spec
//! section: 7.5
//! title: a ?. extension call on a null receiver evaluates neither the argument nor the extension body
//! rule: if it is null the access does not occur and nothing to its right in the chain is evaluated
//! cites: 7.5, 26.5
//! expect: run
//! output: null
//!   -1
module Conf;

import System;
import System.Collections.Generic;

extension Array<E>
  public method Pick(i: int): E
    Console.WriteLine("BODY");
    return this[i];
  end Pick;
end extension;

public class Program
  public static method Arg(): int
    Console.WriteLine("ARG");
    return 0;
  end Arg;

  public static method Main(): int
    var xs: Array<string>? := null;
    var r := xs?.Pick(Arg());
    Console.WriteLine(r ?? "null");
    var ds: Array<double>? := null;
    var q := ds?.Pick(Arg());
    Console.WriteLine((q ?? -1.0).ToString());
    return 0;
  end Main;
end Program;
