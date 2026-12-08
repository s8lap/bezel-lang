//! case: s28_9_8805
//! doc: spec
//! section: 28.9
//! title: an Object? local bound from an Object field keeps the function
//!   value after the field is replaced
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 3.1
//! expect: run
//! stdout: 19900
//! issue: 10254
//! notes: Harvested from the rev-10254 review (corpus-candidates,
//!   q11_typed_nullable_local). The corpus has no leak leg, so this row
//!   pins the observable half only (the displaced function value stays
//!   callable); the leak half is the #10254 gtest.
module Conf;
// trace: T(k): l (declared Object?) reads the closure returning k; Keep(lambda 1000) replaces the field value; l is Fn so the result is l() = k. Summed over 0..199: 19900.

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
    sp.Keep(lambda() => k);
    var l: Object? := sp.last;
    sp.Keep(lambda() => 1000);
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
