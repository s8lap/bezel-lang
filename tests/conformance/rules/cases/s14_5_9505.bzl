//! case: s14_5_9505
//! doc: spec
//! section: 14.5
//! title: a target-bound int fails where K: class
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_05) review
//!   (corpus-candidates).
module Conf;
// trace: The target int? binds K = int, a value type, which fails `where K: class`: rejected at the call.

public static class Q
  public static method MkCls<K>(): owned K? where K: class
    return null;
  end MkCls;
end Q;

public class Program
  public static method Main()
    var r: int? := Q.MkCls();
    Console.WriteLine(r = null);
  end Main;
end Program;
