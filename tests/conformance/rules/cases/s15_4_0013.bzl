//! case: s15_4_0013
//! doc: spec
//! section: 15.4
//! title: return [] from an owned Dictionary method is an empty dictionary
//! rule: the target type determines whether `[]` constructs an empty sequence
//!   collection or an empty dictionary
//! cites: 36.2
//! expect: run
//! stdout: 1
//! issue: 11227
//! notes: issue 11227
module Conf;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(): owned Dictionary<string, int>
    return [];
  end Mk;
  public static method Main(): int
    using var d := Mk();
    d["a"] := 1;
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end Program;
