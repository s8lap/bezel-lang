//! case: s22_5_9908
//! doc: spec
//! section: 22.5
//! title: a parameter default may call a static method of another class
//! rule: call static methods, including factory methods that return owned
//!   instances
//! cites: 22.5
//! expect: run
//! stdout: h
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   n04_other_class_static_default).  Accepting twin of the rejections. Trace:
//!   H.S() is a static call and returns "h".
module Conf;

import System;

class H
  public static method S(): string => "h";
end H;

class K
  public method M(s: string := H.S()): string => s;
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
