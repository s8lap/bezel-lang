//! case: s22_5_9904
//! doc: spec
//! section: 22.5
//! title: a second default after a clean first default may not call the
//!   inherited ToString by bare name
//! rule: reference instance state (`this`, instance fields, instance
//!   properties)
//! cites: 22.5, 2.7, 8.1
//! expect: reject
//! diagnostic: instance state
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   n09_second_default_after_clean).  The first default `"a"` is legal; only the
//!   second reads instance state, so the rejection is at that parameter. The
//!   accepting twins are s22_5_9905 to s22_5_9911. The wording is reported, not
//!   gated.
module Conf;

import System;

class K
  public method M(a: string := "a", b: string := ToString()): string => a + b;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
