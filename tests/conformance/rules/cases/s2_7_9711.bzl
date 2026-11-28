//! case: s2_7_9711
//! doc: spec
//! section: 2.7
//! title: a local named like a built-in head reads its instance property as member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7, 2.3, stdlib 3.1
//! expect: run
//! stdout: 4
//! notes: Harvested from the #9541 review (r43-rev-c238-9541, probe s08). The local Stopwatch (a
//!   StringBuilder value, the imported Stopwatch type shadowed by local scope) resolves as a value at
//!   the head, so Stopwatch.Length is a plain instance read of the 4-character builder. The #9541
//!   refusal keys on a head that resolves to the built-in TYPE and must not fire here.
module Conf;

import System.Diagnostics;

public class Program
  public static method Main()
    var Stopwatch := new StringBuilder("abcd");
    Console.WriteLine(Stopwatch.Length);
  end Main;
end Program;
