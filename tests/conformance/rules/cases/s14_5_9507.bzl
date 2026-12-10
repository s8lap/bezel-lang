//! case: s14_5_9507
//! doc: spec
//! section: 14.5
//! title: a target-bound class with no parameterless constructor fails where
//!   K: new()
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_07) review
//!   (corpus-candidates).
module Conf;
// trace: The target NoDef binds K = NoDef, which declares only a one-parameter constructor and so fails
//   `where K: class, new()`: rejected at the call.

public class NoDef
  public constructor(n: int) end constructor;
end NoDef;
public static class Q
  public static method NewCls<K>(): owned K where K: class, new()
    return new K();
  end NewCls;
end Q;

public class Program
  public static method Main()
    var r: NoDef := Q.NewCls();
    Console.WriteLine(1);
  end Main;
end Program;
