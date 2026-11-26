//! case: s22_8_9900
//! doc: spec
//! section: 22.8
//! title: a self-constructing auto-property initializer initializes every instance's fields once
//! rule: Field initializers run exactly once per instance construction
//! cites: 23.1, 22.12
//! expect: run
//! output: 14500
//!   1
//!   4
//!   5
//! notes: Harvested from the #9448 review (r43-rev-m192-9448, probe r1_cond_run). A terminating
//!   self-construction in an auto-property initializer; the mutable public static counter draws the
//!   section 22.12 warning, which the case does not assert.
module Conf;

import System;

public class K
  public static n: int := 0;
  public static method Bump(): int
    K.n := K.n + 1;
    return K.n;
  end Bump;
  public property Id: int := K.Bump();
  public property Sum: int := (if K.n < 5 then (new K()).Sum + 1 else 0);
end K;

public class Program
  public static method Main(): int
    var acc: int := 0;
    for var i in 0 ..< 100 do
      K.n := 0;
      var k := new K();
      acc := acc + k.Id * 100 + k.Sum * 10 + K.n;
    end for;
    Console.WriteLine(acc);
    K.n := 0;
    var k2 := new K();
    Console.WriteLine(k2.Id);
    Console.WriteLine(k2.Sum);
    Console.WriteLine(K.n);
    return 0;
  end Main;
end Program;
