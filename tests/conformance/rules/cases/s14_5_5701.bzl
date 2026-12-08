//! case: s14_5_5701
//! doc: spec
//! section: 14.5
//! title: a reordered named argument binds the same parameter as the in-order spelling for inference
//! rule: Inference runs after arity filtering and named-argument binding
//! cites: 14.5, 22.5, 15.4
//! expect: run
//! stdout: 5
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: `p := a` is self-determined (Array<int>) and binds T := int whatever its written position (22.5); the literal `[1, 2]` at q binds nothing and is typed against Array<int> (14.5 "An argument that bound nothing is still checked"). Two returns 3 + 2.
public class G
  public static method Two<T>(p: Array<T>, q: Array<T>): int
    return p.Count + q.Count;
  end Two;
end G;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3];
    Console.WriteLine(G.Two(q := [1, 2], p := a));
    return 0;
  end Main;
end Program;
