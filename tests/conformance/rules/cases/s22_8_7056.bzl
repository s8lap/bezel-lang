//! case: s22_8_7056
//! doc: spec
//! section: 22.8
//! title: two declared members' initializers each run once, in declaration order
//! rule: Field initializers run exactly once per instance construction. They
//!   execute as step 2 of the constructor whose chaining position holds `base(...)`
//!   or the implicit `base()` — the constructor at the end of any `this(...)` chain.
//! cites: 22.8, 9.1
//! expect: run
//! output: 5 1 2 n=2
//! notes: Harvested from the #8080 review's corpus-candidates
//!   (d37_two_members_two_counters). The two members' initializers run as
//!   step 2 of the construction in declaration order, so the first holds the
//!   counter's first value and the second its second, and the counter reads 2.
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
  public equality skip Y: int := Counter.Next();
  public constructor(a: int)
    A := a;
  end constructor;
end R;
public class Program
  public static method Main(): int
    Counter.N := 0;
    var r := new R(5);
    Console.WriteLine($"{r.A} {r.X} {r.Y} n={Counter.N}");
    return 0;
  end Main;
end Program;
