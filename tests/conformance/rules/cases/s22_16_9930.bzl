//! case: s22_16_9930
//! doc: spec
//! section: 22.16
//! title: an interface implementation may not declare a requires clause
//! rule: An override or implementation may not declare `requires` clauses.
//!   Strengthening a precondition breaks every caller dispatching through the
//!   base contract, and no weakening syntax exists in this revision: the
//!   override's effective precondition is the inherited one, verbatim.
//! cites: 22.16
//! expect: reject
//! diagnostic: requires
//! issue: 7615
//! notes: The ISSUE's literal repro (#7615). The OVERRIDE half of rule 3 was
//!   enforced (the override-validation site); the IMPLEMENTATION half had no
//!   site, so this program compiled clean on the base (r30-c1). The admitting
//!   twin is s22_16_9931.
module Conf;

public interface IHalf
  method Half(x: int): int;
end IHalf;

public class C : IHalf
  public method Half(x: int): int
    requires(x > 5)

    return x / 2;
  end Half;
end C;

public class Program
  public static method Main(): int => 0;
end Program;
