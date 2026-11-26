//! case: s22_8_9905
//! doc: spec
//! section: 22.8
//! title: a non-generic derived constructor building its own class runs base,
//!   fields, body in order
//! rule: Field initializers run as part of construction in textual declaration
//!   order.
//! cites: 22.8, 22.7
//! expect: run
//! output: base1
//!   field2
//!   body3
//!   base4
//!   field5
//!   body6
//!   base7
//!   field8
//!   body9
//!   end10
//!   end11
//!   end12
//!   2
//!   5
//!   8
//! notes: Harvested from the #9499 review (r43-rev-m202-9499, probe
//!   q13b_sidefx_nongeneric). The non-generic twin of s22_8_9904, with the
//!   identical trace.
module Conf;

import System;

class Log
  public static Count: int := 0;
  public static method Tick(tag: string): int
    Count := Count + 1;
    Console.WriteLine(tag + Count.ToString());
    return Count;
  end Tick;
end Log;

class B
  public W: int;

  public constructor(w: int)
    this.W := w;
    Log.Tick("base");
  end constructor;
end B;

class K : B
  public F: int := Log.Tick("field");
  public owned Kid: K?;

  public constructor(v: int, n: int)
    base(v);
    Log.Tick("body");
    if n > 0 then
      this.Kid := new K(v, n - 1);
    end;
    Log.Tick("end");
  end constructor;
end K;

class C
  public static method Main(): int
    using var k := new K(1, 2);
    Console.WriteLine(k.F);
    Console.WriteLine(k.Kid!.F);
    Console.WriteLine(k.Kid!.Kid!.F);
    return 0;
  end Main;
end C;
