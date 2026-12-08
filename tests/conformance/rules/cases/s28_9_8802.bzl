//! case: s28_9_8802
//! doc: spec
//! section: 28.9
//! title: a function value read into a local survives a string stored over it
//!   in the Object field
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 3.1
//! expect: run
//! stdout: 39800
//! issue: 10254
//! notes: Harvested from the rev-10254 review (corpus-candidates,
//!   p12_string_over_fn_owner_alive). The corpus has no leak leg, so
//!   this row pins the observable half only (the displaced function
//!   value stays callable); the leak half is the #10254 gtest.
module Conf;
// trace: T(k): f returns k; Keep(f) stores it in sp.last; l reads it; sp.last := "s" displaces it. f() = k and (l! as Fn)!() = k (the same closure, still held by f and l), so T = 2k; summed over 0..199: 2*19900 = 39800.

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
    var f: Fn := lambda() => k;
    sp.Keep(f);
    var l := sp.last;
    sp.last := "s";
    var r := f();
    if l is Fn then r := r + (l! as Fn)!(); end if;
    return r;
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
