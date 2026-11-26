//! case: s22_5_9906
//! doc: spec
//! section: 22.5
//! title: a method parameter default may read another parameter that appears
//!   earlier
//! rule: read other parameters appearing earlier in the same parameter list
//! cites: 22.5
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   m10_earlier_param_default).  Accepting twin of the rejections. Trace: x
//!   defaults to 1, y defaults to x + 1 = 2, and M returns y.
module Conf;

import System;

class K
  public method M(x: int := 1, y: int := x + 1): int => y;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
