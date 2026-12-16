//! case: s22_16_9940
//! doc: spec
//! section: 22.16
//! title: a plain method that implements no interface member keeps its requires clause
//! rule: A method or constructor declaration may carry contract clauses between its
//!   signature and its body
//! cites: 22.16
//! expect: accept
//! issue: 7615
//! notes: The must-still-admit shape next to rule 3's rejection — the plain-method
//!   twin of the interface implementation. Accepted on the base (r30-c1) and with
//!   the #7615 fix.
module Conf;

public class C
  public method Half(x: int): int
    requires(x > 5)

    return x / 2;
  end Half;
end C;
