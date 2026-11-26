//! case: s19_2_9901
//! doc: spec
//! section: 19.2
//! title: a case result with a throwing arm yields the other arm's value, 200
//!   times
//! rule: In expression position, the ownership of the `case` result follows the
//!   arm-meet rule
//! cites: 19.2, 28.3
//! expect: run
//! stdout: 20400
//! notes: Harvested from the #9472 review (r43-rev-m203-9472, probe q06_throw).
//!   Trace per iteration: Get(0) takes arm 0 and returns 101; Get(1) takes the
//!   throwing arm and the catch adds 1; 102 * 200 = 20400.
module Conf;

import System;

public class Program
  static method Get(k: int): int
    var f: (int) -> int := lambda(x: int): int => x + 100;
    var a := (case k of 0 => f, _ => throw new Exception("no"));
    return a(1);
  end Get;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Get(0);
      try
        t := t + Program.Get(1);
      catch e: Exception =>
        t := t + 1;
      end;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
