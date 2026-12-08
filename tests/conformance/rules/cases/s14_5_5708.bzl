//! case: s14_5_5708
//! doc: spec
//! section: 14.5
//! title: a named call that supplies the T-mentioning optional parameter binds T from it in any order
//! rule: Inference runs after arity filtering and named-argument binding
//! cites: 14.5, 22.5
//! expect: run
//! stdout: 1
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: xs := a is self-determined (Array<int>) and binds T := int at xs wherever it is written (22.5); Opt returns n, which is 1.
public class G
  public static method Opt<T>(n: int, xs: Array<T>? := null, b: bool := false): int
    return n;
  end Opt;
end G;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3];
    Console.WriteLine(G.Opt(b := true, xs := a, n := 1));
    return 0;
  end Main;
end Program;
