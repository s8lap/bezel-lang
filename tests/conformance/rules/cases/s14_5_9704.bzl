//! case: s14_5_9704
//! doc: spec
//! section: 14.5
//! title: a record-typed closed overload is selected once the open generic overload drops out
//! rule: a candidate whose inference fails is inapplicable and drops out (the call then resolves among
//!   the remaining candidates as usual)
//! cites: 14.5, 22.6, 9.1
//! expect: run
//! stdout: closedpt:3,4
//! notes: Harvested from rev-m114 (c04; review of r45-m114-lambda-infer-xmod-open, #10483 #10487). A
//!   record-typed instantiation of the c01 shape (the record is a value-shaped parameter type in the
//!   closed overload).
module Conf;
// trace: Phase 1: T := int from x. Phase 2: g's R is free, inference fails, generic candidate drops out. Closed overload: r is Pt (from the slot (Pt) -> string), f's lambda yields `new Pt(3, 4)` (v = 3, v + 1 = 4); g renders "3" + "," + "4" = "3,4"; result "closedpt:" + "3,4".
public record Pt(X: int, Y: int);
public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
  public static method Run(g: (Pt) -> string, f: (int) -> Pt, x: int): string
    return "closedpt:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Run(lambda(r) => r.X.ToString() + "," + r.Y.ToString(), lambda(v) => new Pt(v, v + 1), 3));
    return 0;
  end Main;
end Program;
