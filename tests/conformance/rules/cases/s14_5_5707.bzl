//! case: s14_5_5707
//! doc: spec
//! section: 14.5
//! title: the positional spelling of a call that omits the T-mentioning optional parameter leaves T
//!   unbound
//! rule: omitted optional parameters contribute nothing
//! cites: 14.5
//! expect: reject
//! diagnostic: cannot infer the type argument
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES). Accepting twin
//!   is s14_5_5708.
module Conf;
import System;
// trace: Opt(1) omits xs and b; no argument position mentions T and no target context supplies it, so phase 3 rejects, the positional counterpart of s14_5_5706.
public class G
  public static method Opt<T>(n: int, xs: Array<T>? := null, b: bool := false): int
    return n;
  end Opt;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Opt(1));
    return 0;
  end Main;
end Program;
