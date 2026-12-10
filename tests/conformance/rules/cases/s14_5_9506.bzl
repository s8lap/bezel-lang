//! case: s14_5_9506
//! doc: spec
//! section: 14.5
//! title: a target-bound class fails where K: value
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_06) review
//!   (corpus-candidates).
module Conf;
// trace: The target Box? binds K = Box, a class, which fails `where K: value`: rejected at the call.

public class Box
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Box;

public static class Q
  public static method MkVal<K>(): K? where K: value
    return null;
  end MkVal;
end Q;

public class Program
  public static method Main()
    var r: Box? := Q.MkVal();
    Console.WriteLine(r = null);
  end Main;
end Program;
