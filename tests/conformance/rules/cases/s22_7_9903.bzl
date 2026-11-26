//! case: s22_7_9903
//! doc: spec
//! section: 22.7
//! title: a generic constructor chaining to its own class three deep, at int
//!   and string, 200 times
//! rule: A call to an `abstract` (or any virtual-family) member on `this` from
//!   a constructor body is governed by
//! cites: 22.7, 22.8
//! expect: run
//! output: 20500
//!   5
//!   hey
//!   3
//! notes: Harvested from the #9499 review (r43-rev-m202-9499, probe
//!   q1_chain_depth). Trace per iteration: the K<int> chain's third V is i, the
//!   Depth two hops down is 2, the K<string> third V is s with Length 1, so i + 3
//!   per iteration: 19900 + 600 = 20500; then 5, hey, and Depth 3.
module Conf;

import System;

class K<T>
  public V: T;
  public Depth: int;
  public owned Next: K<T>?;

  public constructor(v: T, depth: int)
    this.V := v;
    this.Depth := depth;
    if depth < 3 then
      this.Next := new K<T>(v, depth + 1);
    end;
  end constructor;
end K;

class C
  public static method Main(): int
    var total: int := 0;
    for var i in 0 ..< 200 do
      using var k := new K<int>(i, 0);
      using var s := new K<string>("s", 0);
      total := total + k.Next!.Next!.Next!.V + k.Next!.Next!.Depth + s.Next!.Next!.Next!.V.Length;
    end for;
    Console.WriteLine(total);
    using var a := new K<int>(5, 0);
    Console.WriteLine(a.Next!.Next!.Next!.V);
    using var b := new K<string>("hey", 0);
    Console.WriteLine(b.Next!.Next!.Next!.V);
    Console.WriteLine(b.Next!.Next!.Next!.Depth);
    return 0;
  end Main;
end C;
