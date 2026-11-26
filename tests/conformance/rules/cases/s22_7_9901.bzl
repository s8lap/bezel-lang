//! case: s22_7_9901
//! doc: spec
//! section: 22.7
//! title: a generic constructor building a different instantiation of its own
//!   class, 200 times
//! rule: A call to an `abstract` (or any virtual-family) member on `this` from
//!   a constructor body is governed by
//! cites: 22.7, 22.8
//! expect: run
//! output: 20900
//!   outer inner
//! notes: Harvested from the #9499 review (r43-rev-m202-9499, probe
//!   q2_cross_inst). Trace: each K<int>(i, false) builds K<string>("inner",
//!   true), so t adds i + 5 per iteration: 19900 + 1000 = 20900;
//!   K<string>("outer", false) holds the inner "inner".
module Conf;

import System;

class K<T>
  public V: T;
  public owned Other: K<string>?;

  public constructor(v: T, stop: bool)
    this.V := v;
    if stop = false then
      this.Other := new K<string>("inner", true);
    end;
  end constructor;
end K;

class C
  public static method Main(): int
    var t: int := 0;
    for var i in 0 ..< 200 do
      using var k := new K<int>(i, false);
      t := t + k.V + k.Other!.V.Length;
    end for;
    Console.WriteLine(t);
    using var s := new K<string>("outer", false);
    Console.WriteLine(s.V + " " + s.Other!.V);
    return 0;
  end Main;
end C;
