//! case: s22_5_9910
//! doc: spec
//! section: 22.5
//! title: a method body, as opposed to a default, may call the inherited
//!   GetHashCode by bare name
//! rule: call static methods, including factory methods that return owned
//!   instances
//! cites: 22.5, 2.7
//! expect: run
//! stdout: a3
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   n10_clean_default_after_dirty).  The rejection is for a default expression
//!   only; a body is evaluated against the receiver. Accepting twin of the
//!   rejections. Trace: M() returns "a"; Q() returns 3 + h - h = 3; "a" + "3" =
//!   a3.
module Conf;

import System;

class K
  public method M(a: string := "a"): string => a;
  public method Q(b: int := 3): int => b + GetHashCode() - GetHashCode();
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M() + k.Q().ToString());
    return 0;
  end Main;
end C;
