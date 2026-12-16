//! case: s22_16_9941
//! doc: spec
//! section: 22.16
//! title: a record that implements an interface member may not declare a requires
//!   clause
//! rule: An override or implementation may not declare `requires` clauses.
//! cites: 22.16
//! expect: reject
//! diagnostic: requires
//! issue: 7615
//! notes: The record arm of rule 3, next to the class arm (s22_16_9930). Rejected with
//!   the #7615 fix; accepted on the base (r30-c1).
module Conf;

public interface IHalf
  method Half(x: int): int;
end IHalf;

public record C : IHalf
  public method Half(x: int): int
    requires(x > 5)

    return x / 2;
  end Half;
end C;

public class Program
  public static method Main(): int => 0;
end Program;
