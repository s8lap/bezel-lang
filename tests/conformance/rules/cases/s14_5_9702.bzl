//! case: s14_5_9702
//! doc: spec
//! section: 14.5
//! title: the drop-out of the open generic overload does not depend on declaration order
//! rule: each generic candidate infers against the call independently ... a candidate whose inference
//!   fails is inapplicable and drops out (the call then resolves among the remaining candidates as
//!   usual)
//! cites: 14.5, 22.6
//! expect: run
//! stdout: closed:30
//! notes: Harvested from rev-m114 (c02; review of r45-m114-lambda-infer-xmod-open, #10483 #10487). Same
//!   program as the c01 row with the two overloads declared in the other order (candidate inference
//!   is per candidate, so declaration order is no part of it).
module Conf;
// trace: Same trace as s14_5_9701: each generic candidate infers independently (§14.5), the generic one fails at g (R free), drops out, and the closed overload yields "closed:" + "30". Declaration order is not an input to inference or to the §22.6 ranking.
public class G
  public static method Run(g: (int) -> string, f: (int) -> int, x: int): string
    return "closed:" + g(f(x));
  end Run;
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));
    return 0;
  end Main;
end Program;
