//! case: s19_2_9900
//! doc: spec
//! section: 19.2
//! title: a case result over a lambda-valued local and null leaves the source
//!   usable after the case
//! rule: In expression position, the ownership of the `case` result follows the
//!   arm-meet rule
//! cites: 19.2, 28.3
//! expect: run
//! output: 101
//!   102
//! notes: Harvested from the #9472 review (r43-rev-m203-9472, probe
//!   q01_after_use). Trace: k is 0, so a is f; a(1) = 101; the source f is still
//!   usable, f(2) = 102.
module Conf;

import System;

public class Program
  public static method Main(): int
    var k := 0;
    var f: (int) -> int := lambda(x: int): int => x + 100;
    var a := (case k of 0 => f, _ => null);
    if a <> null then
      Console.WriteLine(a(1));
    end;
    Console.WriteLine(f(2));
    return 0;
  end Main;
end Program;
