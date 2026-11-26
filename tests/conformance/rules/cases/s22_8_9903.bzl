//! case: s22_8_9903
//! doc: spec
//! section: 22.8
//! title: a derived class's self-constructing initializer runs the base initializers once per object
//! rule: The base or chained constructor call (`base(...)`, `this(...)`, or implicit `base()`)
//! cites: 23.1, 22.12
//! expect: run
//! output: 1
//!   2
//!   2
//!   6
//! notes: Harvested from the #9448 review (r43-rev-m192-9448, probe r8_inherit). A terminating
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

public class Base
  public property B: int := G.Bump();
end Base;

public class D: Base
  public property Id: int := G.Bump();
  public property S: int := (if G.n < 6 then (new D()).S + 1 else 0);
end D;

public class Program
  public static method Main(): int
    var d := new D();
    Console.WriteLine(d.B);
    Console.WriteLine(d.Id);
    Console.WriteLine(d.S);
    Console.WriteLine(G.n);
    return 0;
  end Main;
end Program;
