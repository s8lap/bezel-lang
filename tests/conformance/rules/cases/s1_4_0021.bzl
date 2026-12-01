//! case: s1_4_0021
//! doc: spec
//! section: 1.4
//! title: the reserved word owned in the name slot of a lambda parameter is refused
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in
//!   Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, 22.3
//! expect: reject
//! diagnostic: reserved word
//! issue: 9994
//! notes: Harvested from the rev-m49 (#9994) review (producer's d02 shape (out owned: Holder in a lambda)
//!   in the rev-m49 matrix; written fresh from 1.4)
module Conf;
// trace: The lambda parameter `out owned: Holder` has no name: the compound lacks one, or the reserved word owned fills the name slot. Either way it is an error at that parameter.

public class Holder
end Holder;

public class Program
  public method F(): int
    var g := lambda(out owned: Holder) => do
    end;
    return 1;
  end F;
end Program;
