//! case: s28_9_8801
//! doc: spec
//! section: 28.9
//! title: a function value read from an Object field stays callable while it
//!   overwrites that field
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 3.1
//! expect: run
//! stdout: 79800
//! issue: 10254
//! notes: Harvested from the rev-10254 review (corpus-candidates,
//!   p10_closure_replaces_field_via_local). The corpus has no leak leg,
//!   so this row pins the observable half only (the displaced function
//!   value stays callable); the leak half is the #10254 gtest.
module Conf;
// trace: T(b,k): the stored closure c is read into l, then called twice through l. Each call runs c, which overwrites b.o with "gone" and returns k+100. The local l keeps c alive, so the second call also returns k+100. T = 2k+200; summed over k = 0..199: 2*19900 + 200*200 = 79800.

import System;
type G := (Box) -> int;
public class Box
  public o: Object?;
  public constructor() this.o := null; end constructor;
end Box;
public class Program
  static method T(b: Box, k: int): int
    b.o := lambda(bx: Box): int => do
      bx.o := "gone";
      return k + 100;
    end;
    var l := b.o;
    var r := 0;
    if l is G then r := (l! as G)!(b); end if;
    if l is G then r := r + (l! as G)!(b); end if;
    return r;
  end T;
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      total := total + Program.T(b, i);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
