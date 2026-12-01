//! case: s1_4_0020
//! doc: spec
//! section: 1.4
//! title: the reserved word owned in the name slot of a method parameter is refused
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in
//!   Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, 22.3
//! expect: reject
//! diagnostic: reserved word
//! issue: 9994
//! notes: Harvested from the rev-m49 (#9994) review (producer's d01 shape (out owned: Holder) in the
//!   rev-m49 matrix; written fresh from 1.4 (the name slot admits only an Identifier))
module Conf;
// trace: `out owned: Holder` names no parameter: either the compound has a missing name or `out` is followed by the reserved word owned in the name slot. Both readings are errors; the second is the complete production and the one 1.4 decides. Rejected at that parameter.

public class Holder
end Holder;

public class Program
  public method F(out owned: Holder)
  end F;
end Program;
