//! case: s22_5_9911
//! doc: spec
//! section: 22.5
//! title: a parameter default may read a class constant
//! rule: be a literal, constant, or `default(T)`
//! cites: 22.5
//! expect: run
//! stdout: c
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   m09_static_const_default).  Accepting twin of the rejections. Trace: Tag is
//!   a constant, so the default is "c".
module Conf;

import System;

class K
  public const Tag: string := "c";
  public method M(s: string := Tag): string => s;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
