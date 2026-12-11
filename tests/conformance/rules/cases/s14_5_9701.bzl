//! case: s14_5_9701
//! doc: spec
//! section: 14.5
//! title: an open generic overload with an unclosed lambda parameter drops out; the closed overload wins
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.6
//! expect: run
//! stdout: closed:30
//! notes: Harvested from rev-m114 (c01; review of r45-m114-lambda-infer-xmod-open, #10483 #10487). Single
//!   call; the source looped 100 times for a leak hunt the corpus runner does not decide.
module Conf;
// trace: phase 1 binds T := int from `3`; phase 2 reaches g with R still free (no earlier argument binds it), so g's parameter position is open and inference fails: the generic candidate is inapplicable and drops out. The closed overload remains: r is int, `r.ToString()` is string; v is int, `v * 10` is int; x = 3; f(3) = 30, g(30) = "30", result "closed:" + "30".
public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
  public static method Run(g: (int) -> string, f: (int) -> int, x: int): string
    return "closed:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));
    return 0;
  end Main;
end Program;
