//! case: s14_5_9504
//! doc: spec
//! section: 14.5
//! title: a target-bound int satisfies where K: IComparable<K>
//! rule: A type parameter still unbound is bound from the call's **target
//!   type**, where the call site has one
//! cites: 14.5, 14.2
//! expect: run
//! stdout: True
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_04) review
//!   (corpus-candidates).
module Conf;
// trace: The target int? binds K = int, which satisfies IComparable<int> (stdlib 2.1/2.2 numeric types), so
//   the call is admitted; MkCmp returns null: r = null prints True.

public static class Q
  public static method MkCmp<K>(): owned K? where K: IComparable<K>
    return null;
  end MkCmp;
end Q;

public class Program
  public static method Main()
    var r: int? := Q.MkCmp();
    Console.WriteLine(r = null);
  end Main;
end Program;
