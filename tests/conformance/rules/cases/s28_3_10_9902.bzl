//! case: s28_3_10_9902
//! doc: spec
//! section: 28.3.10
//! title: two owned parameters adopted at different points of a throwing
//!   method, 300 times
//! rule: disposes the value if it is still owned (not already moved-from and
//!   not already explicitly disposed)
//! cites: 28.3.10, 28.8
//! expect: run
//! stdout: 300
//! notes: Harvested from the #9461 review (r43-rev-m184-9461-ff1, probe
//!   r09_two_params). The first parameter is adopted after the first throw point,
//!   the second after the second; every call throws, so the caller counts 300.
module Conf;

import System;

public class Program
  public static method Take(x: owned Array<int>, z: owned Array<int>, c: int): int
    if c = 0 then throw new ArgumentException("a"); end if;
    using var h := move x;
    if c = 1 then throw new ArgumentException("b"); end if;
    using var g := move z;
    throw new ArgumentException("c");
  end Take;

  public static method Main(): int
    var i := 0;
    var acc := 0;
    while i < 300 do
      var a := new Array<int>();
      a.Add(1);
      var b := new Array<int>();
      b.Add(2);
      try
        acc := acc + Take(move a, move b, i mod 3);
      catch ArgumentException =>
        acc := acc + 1;
      end try;
      i := i + 1;
    end while;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
