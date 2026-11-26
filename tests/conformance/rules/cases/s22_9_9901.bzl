//! case: s22_9_9901
//! doc: spec
//! section: 22.9
//! title: an exception from a nested construction of the enclosing generic
//!   class is caught, 200 times
//! rule: When construction throws, the compiler unwinds the
//!   partially-constructed instance
//! cites: 22.9, 28.3.10
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9499 review (r43-rev-m202-9499, probe q5_throw).
//!   Every K<int>(i, 3) recurses three levels and throws at the deepest, so each
//!   outer construction is abandoned and the caller counts 200 catches. The
//!   reclamation of the owned field is the leak side and is not observable here.
module Conf;

import System;

class Res
  public X: int := 1;
end Res;

class K<T>
  public V: T;
  public owned R: Res;

  public constructor(v: T, n: int)
    this.V := v;
    this.R := new Res();
    if n = 0 then
      throw new Exception("boom");
    end;
    var k := new K<T>(v, n - 1);
  end constructor;
end K;

class C
  public static method Main(): int
    var caught: int := 0;
    for var i in 0 ..< 200 do
      try
        var k := new K<int>(i, 3);
      catch e: Exception =>
        caught := caught + 1;
      end;
    end for;
    Console.WriteLine(caught);
    return 0;
  end Main;
end C;
