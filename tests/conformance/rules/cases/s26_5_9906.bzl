//! case: s26_5_9906
//! doc: spec
//! section: 26.5
//! title: an extension over TextReader and TextWriter supplies members their typed values do not declare
//! rule: If the receiver's type declares no instance member of that name, the compiler searches the current
//!   module and all imported modules
//! cites: 26.5, 7.4
//! expect: run
//! output: 7
//!   8
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, a_ext2). The accepting side of the unknown-member
//!   rejection: TextReader declares no Foo and TextWriter no Bar, so 26.5 rule 2 reaches the module's
//!   extension blocks and finds them. Trace: Foo returns 7 and Bar returns 8.
module Conf;

import System;
import System.IO;

public extension TextReader
  public method Foo(): int => 7;
end;

public extension TextWriter
  public method Bar(): int => 8;
end;

public class Program
  public static method Main()
    var t: TextReader := Console.In;
    var w: TextWriter := Console.Out;
    Console.WriteLine(t.Foo());
    Console.WriteLine(w.Bar());
  end Main;
end Program;
