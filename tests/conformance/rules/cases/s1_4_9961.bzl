//! case: s1_4_9961
//! doc: spec
//! section: 1.4
//! title: a field named by a non-reserved identifier next to the same shape is admitted
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, B.1
//! expect: accept
//! issue: 10111
//! notes: Harvested from the #10111 review (rev-m80). The admitting twin of the reserved-word field case.
module Conf;
// trace: `outv` is an ordinary identifier, so the declaration is legal.

public class Holder
  public outv: int;
  public z: int;
end Holder;
