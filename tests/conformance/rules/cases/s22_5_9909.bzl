//! case: s22_5_9909
//! doc: spec
//! section: 22.5
//! title: a parameter named ToString shadows the inherited member in a later
//!   default
//! rule: read other parameters appearing earlier in the same parameter list
//! cites: 22.5, 2.7
//! expect: run
//! stdout: p
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   n01_param_named_tostring).  A parameter is found before the enclosing type's
//!   members (§2.7), so `ToString()` in the second default calls the parameter,
//!   not `this.ToString()`. Accepting twin of the rejections. Trace: M(lambda()
//!   => "p") takes s = ToString() = "p".
module Conf;

import System;

class K
  public method M(ToString: () -> string, s: string := ToString()): string => s;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M(lambda() => "p"));
    return 0;
  end Main;
end C;
