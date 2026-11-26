//! case: s26_5_9900
//! doc: spec
//! section: 26.5
//! title: an unknown member called on a TextReader value is an error even under a chained ToString call
//! rule: the access names no member and is a compile error at the name
//! cites: 26.5, 11.3, 12.1
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, r_tr_chain). TextReader (stdlib 7.4) declares Read,
//!   ReadLine and ReadToEnd, and no extension supplies Bogus, so 26.5 rule 2's search finds nothing. The
//!   chain's `.ToString()` only hides the unresolved call's result. Accepting twin: l7_4_9901.
module Conf;

import System;
import System.IO;

public class Program
  public static method Main()
    var t: TextReader := Console.In;
    Console.WriteLine(t.Bogus().ToString());
  end Main;
end Program;
