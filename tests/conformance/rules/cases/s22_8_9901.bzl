//! case: s22_8_9901
//! doc: spec
//! section: 22.8
//! title: auto-property initializers that construct each other's class initialize every instance once
//! rule: Field initializers run exactly once per instance construction
//! cites: 23.1, 22.12
//! expect: run
//! output: 1
//!   5
//!   6
//! notes: Harvested from the #9448 review (r43-rev-m192-9448, probe r4_mutual_run). A terminating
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

public class A
  public property Id: int := G.Bump();
  public property S: int := (if G.n < 6 then (new B()).S + 1 else 0);
end A;

public class B
  public property Id: int := G.Bump();
  public property S: int := (if G.n < 6 then (new A()).S + 1 else 0);
end B;

public class Program
  public static method Main(): int
    var a := new A();
    Console.WriteLine(a.Id);
    Console.WriteLine(a.S);
    Console.WriteLine(G.n);
    return 0;
  end Main;
end Program;
