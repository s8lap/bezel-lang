//! case: s22_5_9905
//! doc: spec
//! section: 22.5
//! title: a method parameter default may call a static method of the same class
//! rule: call static methods, including factory methods that return owned
//!   instances
//! cites: 22.5
//! expect: run
//! stdout: f
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   m08_static_call_default).  Accepting twin of the rejections s22_5_9900 to
//!   s22_5_9904. Trace: the default F() is a static call and returns "f".
module Conf;

import System;

class K
  public static method F(): string => "f";
  public method M(s: string := F()): string => s;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
