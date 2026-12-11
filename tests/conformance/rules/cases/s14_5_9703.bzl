//! case: s14_5_9703
//! doc: spec
//! section: 14.5
//! title: named arguments leave the open generic overload's g unclosed; the closed overload wins
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.5, 22.6
//! expect: run
//! stdout: closed:30
//! notes: Harvested from rev-m114 (c03; review of r45-m114-lambda-infer-xmod-open, #10483 #10487). Named
//!   arguments bind in any order after positional ones (§22.5). In the call-site order g precedes f,
//!   and in the declared parameter order g precedes f too, so the lambda order is unambiguous.
module Conf;
// trace: Named binding gives g, f, x their lambdas and 3 (§22.5). Phase 1 binds T := int from x. Phase 2 takes g first (call-site order and parameter order agree): R is free, g's parameter position is open, inference fails, the generic candidate drops out. The closed overload gives "closed:" + g(f(3)) = "closed:" + "30".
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
    Console.WriteLine(G.Run(x := 3, g := lambda(r) => r.ToString(), f := lambda(v) => v * 10));
    return 0;
  end Main;
end Program;
