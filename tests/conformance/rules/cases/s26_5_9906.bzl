//! case: s26_5_9906
//! doc: spec
//! section: 26.5
//! title: an extension over TextWriter supplies a member the typed value does not declare
//! rule: If the receiver's type declares no instance member of that name, the compiler searches the current
//!   module and all imported modules
//! cites: 26.5, 7.4
//! expect: run
//! output: 8
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, a_ext2). The accepting side of the unknown-member
//!   rejection: TextWriter declares no Bar, so 26.5 rule 2 reaches the module's extension block and finds
//!   it. Trace: Bar returns 8. The original case also had a TextReader half (Foo returns 7); it was split
//!   out because `var t: TextReader := Console.In` makes the compiler emit an `internal:` warning (#2434).
module Conf;

import System;
import System.IO;

public extension TextWriter
  public method Bar(): int => 8;
end;

public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    Console.WriteLine(w.Bar());
  end Main;
end Program;
