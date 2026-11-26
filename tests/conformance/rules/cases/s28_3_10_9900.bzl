//! case: s28_3_10_9900
//! doc: spec
//! section: 28.3.10
//! title: an owned collection parameter adopted by `using var` and rethrown
//!   from a catch, 200 times
//! rule: disposes the value if it is still owned (not already moved-from and
//!   not already explicitly disposed)
//! cites: 28.3.10, 28.8
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9461 review (r43-rev-m184-9461-ff1, probe
//!   q04_rethrow_in_catch). Every call throws ArgumentException after the
//!   adoption, so the caller's catch counts 200. A double disposal is not
//!   observable without a sanitizer; the program's output is the spec-decided
//!   part.
module Conf;

import System;

public class Program
  public static method Take(x: owned Array<int>, c: bool): int
    using var hold := move x;
    try
      throw new ArgumentException("x");
    catch ArgumentException =>
      throw;
    end try;
    return 0;
  end Take;

  public static method Main(): int
    var i := 0;
    var acc := 0;
    while i < 200 do
      var arr := new Array<int>();
      arr.Add(3);
      try
        acc := acc + Take(move arr, false);
      catch ArgumentException =>
        acc := acc + 1;
      end try;
      i := i + 1;
    end while;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
