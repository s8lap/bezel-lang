//! case: s19_2_9902
//! doc: spec
//! section: 19.2
//! title: a multi-arm case result over two closure locals and null, in a loop,
//!   selects each arm's value
//! rule: In expression position, the ownership of the `case` result follows the
//!   arm-meet rule
//! cites: 19.2, 28.3
//! expect: run
//! stdout: 10200
//! notes: Harvested from the #9472 review (r43-rev-m203-9472, probe q02_loop).
//!   Trace: even i takes f and adds 1 + i, summing 100 + 9900 = 10000; odd i
//!   takes g and adds 2, summing 200; 10200.
module Conf;

import System;

public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var k := i mod 2;
      var f: (int) -> int := lambda(x: int): int => x + i;
      var g: (int) -> int := lambda(x: int): int => x * 2;
      var a := (case k of 0 => f, 1 => g, _ => null);
      if a <> null then
        sum := sum + a(1);
      end;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
