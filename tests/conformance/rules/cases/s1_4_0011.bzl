//! case: s1_4_0011
//! doc: spec
//! section: 1.4
//! title: a reserved word used as a positional record field name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, A.3
//! expect: reject
//! diagnostic: reserved word
//! notes: Harvested from the #9971 review (rev-m09m13, probe cand_s1_4_positional_reserved_two, reduced to
//!   the single positional-field site; the probe's second declaration and later error are dropped).
//!   `new` is unconditionally reserved (B.1), not a contextual keyword (B.2), and the positional-field
//!   name slot is an Identifier (A.3 PositionalField). The twin with a legal name compiles.
module Conf;

public record S(new: int);

public class Program
  public static method Main()
  end Main;
end Program;
