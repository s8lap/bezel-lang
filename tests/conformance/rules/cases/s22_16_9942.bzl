//! case: s22_16_9942
//! doc: spec
//! section: 22.16
//! title: a derived class inheriting an interface implementation with a requires
//!   clause is rejected
//! rule: An override or implementation may not declare `requires` clauses.
//! cites: 22.16
//! expect: reject
//! diagnostic: requires
//! issue: 7615
//! notes: The implementation carries a requires clause and the derived class inherits
//!   it through the conformance loop. The compiler rejects the program with the
//!   requires diagnostic (the runner matches the diagnostic text, not how many
//!   times it is reported). Rejected with the #7615 fix; accepted on the base
//!   (r30-c1).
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

public class D : C
end D;

public class Program
  public static method Main(): int => 0;
end Program;
