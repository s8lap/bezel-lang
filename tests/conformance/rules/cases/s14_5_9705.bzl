//! case: s14_5_9705
//! doc: spec
//! section: 14.5
//! title: a string-typed closed overload is selected once the open generic overload drops out
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.6
//! expect: run
//! stdout: closedS:q?!
//! notes: Harvested from rev-m114 (c05; review of r45-m114-lambda-infer-xmod-open, #10483 #10487).
//!   String-typed instantiation of the c01 shape.
module Conf;
// trace: Phase 1: T := string from "q". Phase 2: g's R is free, inference fails, generic candidate drops out. Closed overload: f("q") = "q" + "?" = "q?"; g("q?") = "q?" + "!" = "q?!"; result "closedS:" + "q?!".
public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
  public static method Run(g: (string) -> string, f: (string) -> string, x: string): string
    return "closedS:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Run(lambda(r) => r + "!", lambda(v) => v + "?", "q"));
    return 0;
  end Main;
end Program;
