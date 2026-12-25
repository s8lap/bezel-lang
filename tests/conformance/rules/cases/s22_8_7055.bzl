//! case: s22_8_7055
//! doc: spec
//! section: 22.8
//! title: a constructor that chains via `this(...)` runs the initializers once, in the chained-to constructor
//! rule: A constructor that chains via `this(...)` skips steps 0 and 2: its
//!   effective sequence is the chained `this(...)` call, then its own body.
//! cites: 22.8, 22.10
//! expect: run
//! output: 5 1 n=1
//! notes: Harvested from the #8080 review's corpus-candidates
//!   (d11_body_chain1). The one-argument constructor chains to the
//!   two-argument one, so the field initializer runs in the constructor at the
//!   END of the chain, once: the counter reads 1.
module Conf;
import System;
public class Counter
  public static N: int := 0;
  public static method Next(): int
    N := N + 1;
    return N;
  end Next;
end Counter;
public class K
  public A: int;
  public X: int := Counter.Next();
  public constructor(a: int) this(a, 0); end constructor;
  public constructor(a: int, k: int)
    A := a + k;
  end constructor;
end K;
public class Program
  public static method Main(): int
    Counter.N := 0;
    var r := new K(5);
    Console.WriteLine($"{r.A} {r.X} n={Counter.N}");
    return 0;
  end Main;
end Program;
