//! case: s22_16_9933
//! doc: spec
//! section: 22.16
//! title: a static member implementing a static interface member may not declare a requires clause
//! rule: An override or implementation may not declare `requires` clauses.
//! cites: 22.16, 11.8
//! expect: reject
//! diagnostic: requires
//! issue: 7615
//! notes: The static arm of rule 3: a `public static` member that implements a
//!   static interface member (§11.8) is an implementation too, so the same
//!   rejection applies. Rejected with the #7615 fix; accepted on the base.
module Conf;

public interface I static method Make(x: int): int; end I;

public class C : I
  public static method Make(x: int): int
    requires(x > 5)

    return x / 2;
  end Make;
end C;

public class Program
  public static method Main(): int => 0;
end Program;
