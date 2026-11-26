//! case: l7_4_9901
//! doc: stdlib
//! section: 7.4
//! title: Read, ReadLine and ReadToEnd are the members a TextReader value offers
//! rule: public method ReadToEnd(): string;
//! cites: 7.4, 2.1
//! expect: accept
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, a_tr). Accepting twin of s26_5_9900 and s26_5_9903
//!   (the declared members, no unknown one). Compile-only and Main-less: the corpus runner feeds no input,
//!   and the program only needs to be admitted.
module Conf;

import System;
import System.IO;

public class Program
  public static method Consume(t: TextReader): string
    var a := t.Read();
    var b := t.ReadLine();
    return t.ReadToEnd();
  end Consume;
end Program;
