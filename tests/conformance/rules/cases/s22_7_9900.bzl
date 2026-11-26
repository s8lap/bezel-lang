//! case: s22_7_9900
//! doc: spec
//! section: 22.7
//! title: mutually recursive generic classes construct each other from their
//!   constructors, 200 times
//! rule: A call to an `abstract` (or any virtual-family) member on `this` from
//!   a constructor body is governed by
//! cites: 22.7, 22.8
//! expect: run
//! output: 19900
//!   m
//! notes: Harvested from the #9499 review (r43-rev-m202-9499, probe q3_mutual).
//!   A constructor body is ordinary statements; the rule line above is the only
//!   constructor-body restriction on observing `this`, and constructing other
//!   instances is not among them. Trace: A(i,4) builds B(i,3), A(i,2), B(i,1),
//!   A(i,0); the V read through four hops is i, summing 0..199 = 19900;
//!   A<string>("m",3) reaches B(2), A(1), B(0), whose V is m.
module Conf;

import System;

class A<T>
  public V: T;
  public owned Bx: B<T>?;

  public constructor(v: T, n: int)
    this.V := v;
    if n > 0 then
      this.Bx := new B<T>(v, n - 1);
    end;
  end constructor;
end A;

class B<T>
  public V: T;
  public owned Ax: A<T>?;

  public constructor(v: T, n: int)
    this.V := v;
    if n > 0 then
      this.Ax := new A<T>(v, n - 1);
    end;
  end constructor;
end B;

class C
  public static method Main(): int
    var t: int := 0;
    for var i in 0 ..< 200 do
      using var a := new A<int>(i, 4);
      t := t + a.Bx!.Ax!.Bx!.Ax!.V;
    end for;
    Console.WriteLine(t);
    using var s := new A<string>("m", 3);
    Console.WriteLine(s.Bx!.Ax!.Bx!.V);
    return 0;
  end Main;
end C;
