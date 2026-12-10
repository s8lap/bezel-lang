//! case: s14_5_9503
//! doc: spec
//! section: 14.5
//! title: a return statement whose target binds K to a conforming record is
//!   admitted
//! rule: A type parameter still unbound is bound from the call's **target
//!   type**, where the call site has one
//! cites: 14.5, 14.2
//! expect: run
//! stdout: True
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_03) review
//!   (corpus-candidates).
module Conf;
// trace: The return type Num? binds K = Num; Num implements IComparable<Num>, so the substitution satisfies
//   the where clause. MkCmp returns null, so G() = null prints True.

public record Num: IComparable<Num>
  public method CompareTo(other: Num): int
    return 0;
  end CompareTo;
end Num;

public static class Q
  public static method MkCmp<K>(): owned K? where K: IComparable<K>
    return null;
  end MkCmp;
end Q;

public class Program
  public static method G(): Num?
    return Q.MkCmp();
  end G;
  public static method Main()
    Console.WriteLine(G() = null);
  end Main;
end Program;
