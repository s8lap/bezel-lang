//! case: s28_9_8804
//! doc: spec
//! section: 28.9
//! title: two locals bound from one Object field each keep the function value
//!   after the field is replaced
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 3.1
//! expect: run
//! stdout: 39800
//! issue: 10254
//! notes: Harvested from the rev-10254 review (corpus-candidates,
//!   q08_two_locals_same_field). The corpus has no leak leg, so this row
//!   pins the observable half only (the displaced function value stays
//!   callable); the leak half is the #10254 gtest.
module Conf;
// trace: T(k): a and b both read the closure returning k; Keep(lambda 1000) replaces the field value. r = a() + b() = k + k = 2k; summed over 0..199: 39800.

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
    var a := sp.last;
    var b := sp.last;
    sp.Keep(lambda() => 1000);
    var r := 0;
    if a is Fn then r := (a! as Fn)!(); end if;
    if b is Fn then r := r + (b! as Fn)!(); end if;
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
