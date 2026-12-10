//! case: s14_5_9501
//! doc: spec
//! section: 14.5
//! title: a typed local whose target binds K to a non-IComparable class is
//!   rejected
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_01) review
//!   (corpus-candidates).
module Conf;
// trace: K is bound only from the target type Box? (phase 3, through the nullable wrapping), so K = Box. Box
//   does not implement IComparable<Box>, so the check on the full substitution fails: rejected at the call.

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
  public static method Main()
    var r: Box? := Q.MkCmp();
    Console.WriteLine(r = null);
  end Main;
end Program;
