//! case: s28_3_10_9903
//! doc: spec
//! section: 28.3.10
//! title: an owned OwningArray parameter is disposed exactly once on each of
//!   three throw edges
//! rule: disposes the value if it is still owned (not already moved-from and
//!   not already explicitly disposed)
//! cites: 28.3.10, 28.4, 28.8
//! expect: run
//! output: D
//!   D
//!   D
//!   3
//! notes: Harvested from the #9461 review (r43-rev-m184-9461-ff1, probe
//!   t03_owning_nested). Trace: c = 0 throws before the adoption, c = 1 and c = 2
//!   after it; on each edge the one element's destructor runs once, three D
//!   lines, then the catch count 3. A second disposal would print more D lines,
//!   which is host-independent output.
module Conf;

import System;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  destructor
    Console.WriteLine("D");
  end destructor;
end Pt;

public class Program
  public static method Take(x: owned OwningArray<Pt>, c: int): int
    if c = 0 then throw new ArgumentException("a"); end if;
    using var h := move x;
    if c = 1 then throw new ArgumentException("b"); end if;
    throw new ArgumentException("c");
  end Take;

  public static method Main(): int
    var i := 0;
    var acc := 0;
    while i < 3 do
      var arr := new OwningArray<Pt>();
      arr.Add(new Pt(3));
      try
        acc := acc + Take(move arr, i);
      catch ArgumentException =>
        acc := acc + 1;
      end try;
      i := i + 1;
    end while;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
