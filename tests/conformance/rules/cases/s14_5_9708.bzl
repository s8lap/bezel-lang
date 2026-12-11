//! case: s14_5_9708
//! doc: spec
//! section: 14.5
//! title: the same drop-out at a generic class's static method pair under `B<int>`
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.6, 22.12
//! expect: run
//! stdout: closed:30
//! notes: Harvested from rev-m114 (c08; review of r45-m114-lambda-infer-xmod-open, #10483 #10487).
//!   Method-level R is the only inferred parameter; T is closed to int by `B<int>`.
module Conf;
// trace: `B<int>.Run` substitutes T := int. The generic candidate Run<R>(g: (R) -> string, f: (int) -> R, x: int) has method-level R: phase 1 binds nothing for R (x is int, no annotated lambda); phase 2 reaches g with R free, inference fails, the candidate drops out. The closed Run(g: (int) -> string, f: (int) -> int, x: int) remains: f(3) = 30, g(30) = "30", "closed:" + "30".
public class B<T>
  public static method Run<R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
  public static method Run(g: (int) -> string, f: (T) -> int, x: T): string
    return "closed:" + g(f(x));
  end Run;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine(B<int>.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));
    return 0;
  end Main;
end Program;
