//! case: s22_5_9907
//! doc: spec
//! section: 22.5
//! title: a parameter default may call members on literal receivers, which are
//!   not instance state
//! rule: be a literal, constant, or `default(T)`
//! cites: 22.5
//! expect: run
//! stdout: 50True
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   n03_qualified_literal_default).  The receivers are literals, so the calls
//!   carry no implicit `this`; accepting twin of the rejections. Trace:
//!   5.ToString() is "5"; "ab".GetHashCode() minus itself is 0; "a".Equals("a")
//!   is True; "5" + "0" + "True" = 50True.
module Conf;

import System;

class K
  public method M(s: string := 5.ToString(), h: int := "ab".GetHashCode() - "ab".GetHashCode(), e: bool := "a".Equals("a")): string => s + h.ToString() + e.ToString();
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
