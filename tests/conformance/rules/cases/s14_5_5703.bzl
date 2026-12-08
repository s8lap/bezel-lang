//! case: s14_5_5703
//! doc: spec
//! section: 14.5
//! title: a reordered named collection literal as the only T-mentioning argument leaves T unbound
//! rule: A type parameter that remains unbound — it appears in no self-determined argument position and
//!   no target context supplies it — is a compile error naming the parameter
//! cites: 14.5, 22.5, 15.4
//! expect: reject
//! diagnostic: cannot infer the type argument
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES). Accepting twin
//!   is s14_5_5702.
module Conf;
import System;
// trace: after named-argument binding, xs is the only T-mentioning parameter and its argument is a collection literal, which binds nothing (14.5 phase 1); b is bool, n is int. T remains unbound and no target context supplies it, so phase 3 rejects the call, the same call as the in-order spelling. The twin s14_5_5702 supplies `xs := a`.
public class G
  public static method Mix<T>(n: int, xs: Array<T>, b: bool := false): int
    return xs.Count + n;
  end Mix;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Mix(1, b := true, xs := [1, "s"]));
    return 0;
  end Main;
end Program;
