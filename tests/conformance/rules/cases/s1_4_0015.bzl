//! case: s1_4_0015
//! doc: spec
//! section: 1.4
//! title: a reserved word used as a choice case payload field name is rejected
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in
//!   Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, B.1, 35.1
//! expect: reject
//! diagnostic: reserved word
//! issue: 9983
//! notes: The case payload field grammar takes an Identifier in the name slot; `out` is reserved (B.1).
//!   The accepting twin is the last case of this group. Harvested from the #9983 review (rev-m17m18).
module Conf;

public choice Ch
  Other(out: int);
end Ch;

public class Program
  public static method Main()
    Console.WriteLine("x");
  end Main;
end Program;
