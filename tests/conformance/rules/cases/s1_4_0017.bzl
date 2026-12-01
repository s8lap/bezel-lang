//! case: s1_4_0017
//! doc: spec
//! section: 1.4
//! title: the same declarations with non-reserved names are admitted
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in
//!   Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, B.1
//! expect: run
//! output: 1
//! issue: 9983
//! notes: Accepting twin of the four preceding rejects: an enum constant, a choice case and payload field,
//!   and a local const, all spelled with names that are not reserved (`outv`, `outc`). Harvested from
//!   the #9983 review (rev-m17m18).
module Conf;

public enum E
  A, outv;
end E;

public choice Ch
  Some(outv: int),
  Other;
end Ch;

public class Program
  public static method Main()
    const outc: int := 1;
    Console.WriteLine(outc);
  end Main;
end Program;
