//! case: s22_16_9943
//! doc: spec
//! section: 22.16
//! title: an override of an implementing member that declares requires is rejected
//! rule: An override or implementation may not declare `requires` clauses.
//! cites: 22.16
//! expect: reject
//! diagnostic: requires
//! issue: 7615
//! notes: The override site declares requires and is rejected by rule 3. The runner
//!   matches the diagnostic text only, not a count. Rejected on the base (r30-c1)
//!   as well (the override half of rule 3 was already enforced), so this case is
//!   green on the base and pins the override-site half, not the fix's new
//!   rejection.
module Conf;

public interface IHalf
  method Half(x: int): int;
end IHalf;

public class B
  public virtual method Half(x: int): int
    return x;
  end Half;
end B;

public class C : B, IHalf
  public override method Half(x: int): int
    requires(x > 5)

    return x;
  end Half;
end C;

public class Program
  public static method Main(): int => 0;
end Program;
