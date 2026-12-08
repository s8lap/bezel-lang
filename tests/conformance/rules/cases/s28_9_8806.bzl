//! case: s28_9_8806
//! doc: spec
//! section: 28.9
//! title: each recursion level reads the function value its caller stored in
//!   the Object field and calls it
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 3.1
//! expect: run
//! stdout: 79600
//! issue: 10254
//! notes: Harvested from the rev-10254 review (corpus-candidates,
//!   q09_recursive_overwrite). The corpus has no leak leg, so this row
//!   pins the observable half only (the displaced function value stays
//!   callable); the leak half is the #10254 gtest.
module Conf;
// trace: T(k): Keep(lambda k). R(sp,d,k) reads l, stores lambda() => d*0+k (value k), recurses while d>0, then adds l() = k (every stored closure returns k). Levels d = 3,2,1,0 each add k, so T = 4k; summed over 0..199: 4*19900 = 79600.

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
  static method R(sp: Spy, d: int, k: int): int
    var l := sp.last;
    sp.Keep(lambda() => d * 0 + k);
    var r := 0;
    if d > 0 then r := Program.R(sp, d - 1, k); end if;
    if l is Fn then r := r + (l! as Fn)!(); end if;
    return r;
  end R;
  static method T(k: int): int
    var sp := new Spy();
    sp.Keep(lambda() => k);
    return Program.R(sp, 3, k);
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
