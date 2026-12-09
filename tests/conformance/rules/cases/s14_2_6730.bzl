//! case: s14_2_6730
//! doc: spec
//! section: 14.2
//! title: Math.Min at an explicit nullable record type argument is rejected
//! rule: a class or interface bound admits only non-nullable substitutions,
//!   as `where T: class` does
//! cites: 14.2, 14.5, 7.1
//! expect: reject
//! diagnostic: constraint
//! issue: 10471
//! notes: Harvested from the rev-m36 review (#10471). One error site; the
//!   accepting twin differs only at that site (the accepting twin is
//!   s14_2_6731).
module Conf;
public record Ver: IComparable<Ver>
  public M: int;
  public constructor(m: int) this.M := m; end constructor;
  public method CompareTo(other: Ver): int => this.M - other.M;
end Ver;
public class Program
  public static method Main(): int
    var a := new Ver(1);
    var b := new Ver(2);
    var r := Math.Min<Ver?>(a, b);
    return 0;
  end Main;
end Program;
