//! case: s22_8_9904
//! doc: spec
//! section: 22.8
//! title: a generic derived constructor building its own class runs base,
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
//!   q13_sidefx_generic). Trace: the outermost K<int>(1, 2) runs base (tick 1),
//!   its field initializer (2), its body (3), then constructs K<int>(1, 1): base
//!   4, field 5, body 6, then K<int>(1, 0): base 7, field 8, body 9, end 10; the
//!   middle one ends 11 and the outer one 12. The F fields read 2, 5 and 8.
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

class B<T>
  public W: T;

  public constructor(w: T)
    this.W := w;
    Log.Tick("base");
  end constructor;
end B;

class K<T> : B<T>
  public F: int := Log.Tick("field");
  public owned Kid: K<T>?;

  public constructor(v: T, n: int)
    base(v);
    Log.Tick("body");
    if n > 0 then
      this.Kid := new K<T>(v, n - 1);
    end;
    Log.Tick("end");
  end constructor;
end K;

class C
  public static method Main(): int
    using var k := new K<int>(1, 2);
    Console.WriteLine(k.F);
    Console.WriteLine(k.Kid!.F);
    Console.WriteLine(k.Kid!.Kid!.F);
    return 0;
  end Main;
end C;
