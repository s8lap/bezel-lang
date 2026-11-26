//! case: s22_9_9900
//! doc: spec
//! section: 22.9
//! title: a throw from a nested self-constructing field initializer propagates to the caller
//! rule: The exception then propagates.
//! cites: 22.8, 23.1
//! expect: run
//! output: 100
//!   3
//! notes: Harvested from the #9448 review (r43-rev-m192-9448, probe r9_throw). A terminating self-construction
//!   in an auto-property initializer; the mutable public static counter draws the section 22.12 warning,
//!   which the case does not assert.
module Conf;

import System;

public class P
  public property Name: string := "p";
end P;

public class K
  public static n: int := 0;
  public static method Bump(): int
    K.n := K.n + 1;
    if K.n = 3 then
      throw new InvalidOperationException("boom");
    end if;
    return K.n;
  end Bump;
  private owned held: P := new P();
  public property Id: int := K.Bump();
  public property Sum: int := (if K.n < 5 then (new K()).Sum + 1 else 0);
end K;

public class Program
  public static method Main(): int
    var caught: int := 0;
    for var i in 0 ..< 100 do
      K.n := 0;
      try
        using var k := new K();
        Console.WriteLine("no throw");
      catch
        InvalidOperationException => caught := caught + 1;
      end try;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine(K.n);
    return 0;
  end Main;
end Program;
