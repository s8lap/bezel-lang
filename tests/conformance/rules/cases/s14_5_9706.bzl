//! case: s14_5_9706
//! doc: spec
//! section: 14.5
//! title: a double-typed closed overload is selected once the open generic overload drops out
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.6
//! expect: run
//! stdout: closedD:3
//! notes: Harvested from rev-m114 (c06; review of r45-m114-lambda-infer-xmod-open, #10483 #10487).
//!   Double-typed instantiation of the c01 shape; the double renders by stdlib 2.18's shortest
//!   round-trip rule.
module Conf;
// trace: Phase 1: T := double from 2.0. Phase 2: g's R is free, inference fails, generic candidate drops out. Closed overload: f(2.0) = 2.0 * 1.5 = 3.0; g renders 3.0 as "3" (stdlib 2.18: the shortest string that parses back to the identical value, so 3.0 is "3"); result "closedD:" + "3".
public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
  public static method Run(g: (double) -> string, f: (double) -> double, x: double): string
    return "closedD:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 1.5, 2.0));
    return 0;
  end Main;
end Program;
