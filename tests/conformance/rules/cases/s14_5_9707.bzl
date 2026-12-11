//! case: s14_5_9707
//! doc: spec
//! section: 14.5
//! title: the same drop-out at an instance method pair
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.6
//! expect: run
//! stdout: closed:30
//! notes: Harvested from rev-m114 (c07; review of r45-m114-lambda-infer-xmod-open, #10483 #10487).
//!   Instance-method form of the c01 shape; G has no destructor and no owned field, so it is
//!   trivial-dispose and `using var` is a plain discharge.
module Conf;
// trace: Instance call g.Run: the same per-candidate inference. T := int from 3; g's R is free so the generic instance candidate drops out; the closed instance method gives "closed:" + g(f(3)) = "closed:" + "30".
public class G
  public method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
  public method Run(g: (int) -> string, f: (int) -> int, x: int): string
    return "closed:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    using var g := new G();
    Console.WriteLine(g.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));
    return 0;
  end Main;
end Program;
