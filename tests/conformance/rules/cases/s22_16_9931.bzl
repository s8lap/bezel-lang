//! case: s22_16_9931
//! doc: spec
//! section: 22.16
//! title: the interface member's own requires clause is admitted, and the implementation restates nothing
//! rule: Clauses are inherited verbatim, never restated. An override or
//!   implementing member does not repeat the base or interface clauses; its
//!   invocations are checked against them wherever the member is reached,
//!   directly or by dispatch.
//! cites: 22.16
//! expect: accept
//! issue: 7615
//! notes: The admitting twin of s22_16_9930: a `requires` clause on the
//!   INTERFACE member is legal (rule 1 — the clause is the interface member's
//!   own), and the implementing member repeats nothing. This program is
//!   accepted on the base (r30-c1) and with the #7615 fix: the fix rejects a
//!   `requires` declared BY the implementation, and touches nothing else.
module Conf;

public interface IHalf
  method Half(x: int): int
    requires(x > 0);
end IHalf;

public class C : IHalf
  public method Half(x: int): int
    return x / 2;
  end Half;
end C;
