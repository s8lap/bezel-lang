//! case: s14_5_5702
//! doc: spec
//! section: 14.5
//! title: a named argument after a positional one binds its own parameter wherever it is written
//! rule: Inference runs after arity filtering and named-argument binding
//! cites: 14.5, 22.5
//! expect: run
//! stdout: 4
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: `xs := a` binds T := int at the parameter xs, not at the second written position (22.5); the omitted default and the reorder change nothing. Mix returns xs.Count + n = 3 + 1. Accepting twin of s14_5_5703.
public class G
  public static method Mix<T>(n: int, xs: Array<T>, b: bool := false): int
    return xs.Count + n;
  end Mix;
end G;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3];
    Console.WriteLine(G.Mix(1, b := true, xs := a));
    return 0;
  end Main;
end Program;
