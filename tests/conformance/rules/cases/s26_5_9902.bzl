//! case: s26_5_9902
//! doc: spec
//! section: 26.5
//! title: an unknown member reached through ?. on a nullable Stream is an error
//! rule: the access names no member and is a compile error at the name
//! cites: 26.5, 11.3, 12.1, 7.5
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, r_st_nullcond; the probe's FileStream local is
//!   replaced by a Stream? parameter, FileStream being out of scope of the fix). Stream (stdlib 7.1) has no
//!   member Bogus and no extension supplies one; `?.` does not change the lookup, only whether the call runs
//!   (7.5).
module Conf;

import System;
import System.IO;

public class Program
  public static method Probe(s: Stream?)
    var x := s?.Bogus();
  end Probe;

  public static method Main()
  end Main;
end Program;
