//! case: s14_5_5704
//! doc: spec
//! section: 14.5
//! title: the same reordered call through an instance method leaves T unbound
//! rule: A type parameter that remains unbound — it appears in no self-determined argument position and
//!   no target context supplies it — is a compile error naming the parameter
//! cites: 14.5, 22.5, 15.4
//! expect: reject
//! diagnostic: cannot infer the type argument
//! notes: Harvested from the rev-mm-a review of #10240 (r45-m03-inference, ACCEPT-W-NOTES).
module Conf;
import System;
// trace: as s14_5_5703 at an instance generic method: the literal at xs binds nothing, b is bool, T has no other source and no target context, so phase 3 rejects.
public class G
  public method Inst<T>(b: bool, xs: Array<T>): int
    return xs.Count;
  end Inst;
end G;
public class Program
  public static method Main(): int
    using var g := new G();
    Console.WriteLine(g.Inst(xs := [1, "s"], b := true));
    return 0;
  end Main;
end Program;
