//! case: s22_16_9932
//! doc: spec
//! section: 22.16
//! title: an interface implementation may add an ensures clause
//! rule: An override or implementation may add `ensures` clauses, conjoined
//!   with the inherited ones at its return edges — strengthening the
//!   postcondition, always sound for callers.
//! cites: 22.16
//! expect: accept
//! issue: 7615
//! notes: The must-still-admit shape of rule 2, next to rule 3's rejection:
//!   `ensures` on an implementation is legal (only `requires` is forbidden).
//!   Accepted on the base (r30-c1) and with the #7615 fix.
module Conf;

public interface IHalf
  method Half(x: int): int;
end IHalf;

public class C : IHalf
  public method Half(x: int): int
    ensures(x > 0)

    return x / 2;
  end Half;
end C;
