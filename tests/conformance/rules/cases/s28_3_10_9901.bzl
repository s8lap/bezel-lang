//! case: s28_3_10_9901
//! doc: spec
//! section: 28.3.10
//! title: an owned Dictionary parameter that throws before or after adoption by
//!   `using var`, 200 times
//! rule: disposes the value if it is still owned (not already moved-from and
//!   not already explicitly disposed)
//! cites: 28.3.10, 28.8
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9461 review (r43-rev-m184-9461-ff1, probe
//!   r03_dict). Even iterations throw before the adoption (the parameter's own
//!   cover disposes it), odd ones after (the binding disposes it); every call
//!   throws once and is counted, 200.
module Conf;

import System;

public class Program
  public static method Take(x: owned Dictionary<int, int>, c: bool): int
    if c then throw new ArgumentException("x"); end if;
    using var h := move x;
    throw new ArgumentException("y");
  end Take;

  public static method Main(): int
    var i := 0;
    var acc := 0;
    while i < 200 do
      var arr := new Dictionary<int, int>();
      arr.Add(1, 2);
      try
        acc := acc + Take(move arr, i mod 2 = 0);
      catch ArgumentException =>
        acc := acc + 1;
      end try;
      i := i + 1;
    end while;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
