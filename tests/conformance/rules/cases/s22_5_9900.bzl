//! case: s22_5_9900
//! doc: spec
//! section: 22.5
//! title: a method parameter default that calls the inherited ToString by bare
//!   name is a compile error
//! rule: reference instance state (`this`, instance fields, instance
//!   properties)
//! cites: 22.5, 2.7, 8.1
//! expect: reject
//! diagnostic: instance state
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   m01_method_default_tostring).  A bare `ToString` in a class body is an
//!   implicit `this.ToString` call (§2.7 *Enclosing-type members*, §8.1), so the
//!   default reads instance state. The accepting twins are s22_5_9905 to
//!   s22_5_9911. The wording is reported, not gated.
module Conf;

import System;

class K
  public method M(s: string := ToString()): string => s;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
