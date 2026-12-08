//! case: s14_5_5706
//! doc: spec
//! section: 14.5
//! title: an omitted optional T-mentioning parameter binds nothing, so a named call omitting it leaves T
//!   free
//! rule: omitted optional parameters contribute nothing
//! cites: 14.5, 22.5
//! expect: reject
//! diagnostic: cannot infer the type argument
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES). Accepting twin
//!   is s14_5_5708.
module Conf;
import System;
// trace: xs is omitted, so the default `null` binds nothing (14.5); n is int and b is bool, so no argument position mentions T and no target context supplies it. Phase 3: T is unbound, a compile error. The twin s14_5_5708 supplies xs.
public class G
  public static method Opt<T>(n: int, xs: Array<T>? := null, b: bool := false): int
    return n;
  end Opt;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Opt(n := 1, b := true));
    return 0;
  end Main;
end Program;
