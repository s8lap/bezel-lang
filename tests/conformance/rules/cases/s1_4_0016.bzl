//! case: s1_4_0016
//! doc: spec
//! section: 1.4
//! title: a reserved word used as a local const name is rejected
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in
//!   Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, B.1, 22.3
//! expect: reject
//! diagnostic: reserved word
//! issue: 9983
//! notes: The local const grammar takes an Identifier in the name slot; `out` is reserved (B.1). The
//!   accepting twin is the last case of this group. Harvested from the #9983 review (rev-m17m18).
module Conf;

public class Program
  public static method Main()
    const out: int := 0;
    Console.WriteLine("x");
  end Main;
end Program;
