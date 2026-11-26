//! case: s26_5_9904
//! doc: spec
//! section: 26.5
//! title: an unknown member called on a TextReader read from a field is an error
//! rule: the access names no member and is a compile error at the name
//! cites: 26.5, 11.3, 12.1
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, r_field). The receiver is a readonly field of
//!   declared type TextReader, read through another object.
module Conf;

import System;
import System.IO;

public class Holder
  public readonly _r: TextReader;

  public constructor(r: TextReader)
    _r := r;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var h := new Holder(Console.In);
    Console.WriteLine(h._r.Bogus().ToString());
  end Main;
end Program;
