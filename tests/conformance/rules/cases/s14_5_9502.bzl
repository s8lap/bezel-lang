//! case: s14_5_9502
//! doc: spec
//! section: 14.5
//! title: a return statement whose target binds K to a non-IComparable class
//!   is rejected
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_02) review
//!   (corpus-candidates).
module Conf;
// trace: The return statement's declared return type Box? is a target context (phase 3), binding K = Box,
//   which is not IComparable<Box>: rejected at the call.

public class Box
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Box;

public static class Q
  public static method MkCmp<K>(): owned K? where K: IComparable<K>
    return null;
  end MkCmp;
end Q;

public class Program
  public static method G(): owned Box?
    return Q.MkCmp();
  end G;
  public static method Main()
    Console.WriteLine(G() = null);
  end Main;
end Program;
