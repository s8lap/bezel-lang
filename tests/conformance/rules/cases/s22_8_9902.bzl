//! case: s22_8_9902
//! doc: spec
//! section: 22.8
//! title: a self-constructing initializer in a generic class initializes each instantiation once
//! rule: Field initializers run exactly once per instance construction
//! cites: 23.1, 22.12
//! expect: run
//! output: 1
//!   3
//!   4
//!   5
//!   0
//!   5
//! notes: Harvested from the #9448 review (r43-rev-m192-9448, probe r5_generic_fieldinit). A terminating
//!   self-construction in an auto-property initializer; the mutable public static counter draws the
//!   section 22.12 warning, which the case does not assert.
module Conf;

import System;

public class G
  public static n: int := 0;
  public static method Bump(): int
    G.n := G.n + 1;
    return G.n;
  end Bump;
end G;

public class K<T>
  public property Id: int := G.Bump();
  public property Sum: int := (if G.n < 4 then (new K<T>()).Sum + 1 else 0);
end K;

public class Program
  public static method Main(): int
    var k := new K<int>();
    Console.WriteLine(k.Id);
    Console.WriteLine(k.Sum);
    Console.WriteLine(G.n);
    var s := new K<string>();
    Console.WriteLine(s.Id);
    Console.WriteLine(s.Sum);
    Console.WriteLine(G.n);
    return 0;
  end Main;
end Program;
