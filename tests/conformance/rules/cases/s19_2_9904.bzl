//! case: s19_2_9904
//! doc: spec
//! section: 19.2
//! title: a nested case result with null arms selects the inner arm's closure
//! rule: In expression position, the ownership of the `case` result follows the
//!   arm-meet rule
//! cites: 19.2, 28.3
//! expect: run
//! stdout: 101
//! notes: Harvested from the #9472 review (r43-rev-m203-9472, probe
//!   p12_case_nested). Trace: k is 0, the outer arm 0 is the inner case, whose
//!   arm 0 is f; a(1) = 101.
module Conf;

import System;

public class Program
  public static method Main(): int
    var k := 0;
    var f: (int) -> int := lambda(x: int): int => x + 100;
    var a := (case k of 0 => (case k of 0 => f, _ => null), _ => null);
    if a <> null then
      Console.WriteLine(a(1));
    end;
    return 0;
  end Main;
end Program;
