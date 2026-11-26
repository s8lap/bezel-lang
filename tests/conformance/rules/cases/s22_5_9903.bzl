//! case: s22_5_9903
//! doc: spec
//! section: 22.5
//! title: a lambda default whose body calls the inherited ToString by bare name
//!   is a compile error
//! rule: reference instance state (`this`, instance fields, instance
//!   properties)
//! cites: 22.5, 2.7, 8.1
//! expect: reject
//! diagnostic: instance state
//! notes: Harvested from the #9369 review (r43-rev-m188-9369, probe
//!   n05_lambda_body_in_default).  The lambda captures the implicit `this`, so
//!   the default reads instance state through its body. The accepting twins are
//!   s22_5_9905 to s22_5_9911. The wording is reported, not gated.
module Conf;

import System;

class K
  public method M(f: () -> string := lambda() => ToString()): string => f();
end K;

class C
  public static method Main(): int
    using var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
