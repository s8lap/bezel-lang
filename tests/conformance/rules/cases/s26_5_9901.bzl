//! case: s26_5_9901
//! doc: spec
//! section: 26.5
//! title: an unknown member assigned on a TextWriter value is an error
//! rule: the access names no member and is a compile error at the name
//! cites: 26.5, 11.3, 12.1
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, r_tw_propwrite). TextWriter (stdlib 7.4) declares
//!   Write, WriteLine and Flush and no property Bogus; an extension search supplies none. Accepting twin:
//!   l7_4_9900.
module Conf;

import System;
import System.IO;

public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    w.Bogus := 3;
  end Main;
end Program;
