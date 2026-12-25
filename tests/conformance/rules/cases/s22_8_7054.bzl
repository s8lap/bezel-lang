//! case: s22_8_7054
//! doc: spec
//! section: 22.8
//! title: a record's field initializer runs once per instance construction
//! rule: Field initializers run exactly once per instance construction. They
//!   execute as step 2 of the constructor whose chaining position holds `base(...)`
//!   or the implicit `base()` — the constructor at the end of any `this(...)` chain.
//! cites: 22.8, 9.1
//! expect: run
//! output: 5 1 n=1
//! notes: Harvested from the #8080 review's corpus-candidates
//!   (d10_body_explicit_ctor). The record declares one member with an
//!   initializer, which calls a static counter; the initializer runs as step 2
//!   of the construction, so the counter reads 1 and the member holds the value
//!   the counter returned.
module Conf;
import System;
public class Counter
  public static N: int := 0;
  public static method Next(): int
    N := N + 1;
    return N;
  end Next;
end Counter;
public record R
  public property A: int;
  public equality skip X: int := Counter.Next();
  public constructor(a: int)
    A := a;
  end constructor;
end R;
public class Program
  public static method Main(): int
    Counter.N := 0;
    var r := new R(5);
    Console.WriteLine($"{r.A} {r.X} n={Counter.N}");
    return 0;
  end Main;
end Program;
