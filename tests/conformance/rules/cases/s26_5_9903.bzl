//! case: s26_5_9903
//! doc: spec
//! section: 26.5
//! title: an unknown member called on a TextReader parameter is an error
//! rule: the access names no member and is a compile error at the name
//! cites: 26.5, 11.3, 12.1
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, r_param_chain). The receiver is a parameter rather
//!   than a local, and its result is chained into ToString. Accepting twin: l7_4_9901.
module Conf;

import System;
import System.IO;

public class Program
  public static method F(t: TextReader): string
    return t.Bogus().ToString();
  end F;

  public static method Main()
  end Main;
end Program;
