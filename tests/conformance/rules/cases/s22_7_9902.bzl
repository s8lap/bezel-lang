//! case: s22_7_9902
//! doc: spec
//! section: 22.7
//! title: a generic derived class whose constructor builds its own class, 200
//!   times
//! rule: A call to an `abstract` (or any virtual-family) member on `this` from
//!   a constructor body is governed by
//! cites: 22.7, 22.8
//! expect: run
//! output: 39800
//!   dd
//! notes: Harvested from the #9499 review (r43-rev-m202-9499, probe
//!   q4_derived). Trace: K<int>(i, 3) chains Kid.Kid.Kid, each holding base W =
//!   i, so t adds i + i per iteration: 2 * 19900 = 39800; K<string>("d", 2):
//!   Kid.Kid.W + W = dd.
module Conf;

import System;

class B<T>
  public W: T;

  public constructor(w: T)
    this.W := w;
  end constructor;
end B;

class K<T> : B<T>
  public owned Kid: K<T>?;

  public constructor(v: T, n: int)
    base(v);
    if n > 0 then
      this.Kid := new K<T>(v, n - 1);
    end;
  end constructor;
end K;

class C
  public static method Main(): int
    var t: int := 0;
    for var i in 0 ..< 200 do
      using var k := new K<int>(i, 3);
      t := t + k.Kid!.Kid!.Kid!.W + k.W;
    end for;
    Console.WriteLine(t);
    using var s := new K<string>("d", 2);
    Console.WriteLine(s.Kid!.Kid!.W + s.W);
    return 0;
  end Main;
end C;
