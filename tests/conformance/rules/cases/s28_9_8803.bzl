//! case: s28_9_8803
//! doc: spec
//! section: 28.9
//! title: a function value read from an Object field stays callable after a
//!   string overwrites the field
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 3.1
//! expect: run
//! stdout: 19900
//! issue: 10254
//! notes: Harvested from the rev-10254 review (corpus-candidates,
//!   p13_fn_over_string). The corpus has no leak leg, so this row pins
//!   the observable half only (the displaced function value stays
//!   callable); the leak half is the #10254 gtest.
module Conf;
// trace: T(k): the field holds "s", then Keep stores the closure returning k; l reads it; the field is overwritten with "t". l is Fn, so the result is l() = k. Summed over 0..199: 19900.

import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public constructor() this.last := null; end constructor;
  public method Keep(o: Object)
    this.last := o;
  end Keep;
end Spy;
public class Program
  static method T(k: int): int
    var sp := new Spy();
    sp.last := "s";
    sp.Keep(lambda() => k);
    var l := sp.last;
    sp.last := "t";
    if l is Fn then return (l! as Fn)!(); end if;
    return 0;
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
