//! case: s1_4_9960
//! doc: spec
//! section: 1.4
//! title: a reserved word cannot name a field
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, B.1
//! expect: reject
//! diagnostic: reserved
//! issue: 10111
//! notes: Harvested from the #10111 review (rev-m80). The review's probes name the field in a class whose later text holds a local type; only the reserved-word ground is kept here (the one-diagnostic count is not expressible in a corpus row).
module Conf;
// trace: `out` is a reserved word (Appendix B.1), not a contextual keyword, so it may not name the field.

public class Holder
  public out: int;
  public z: int;
end Holder;
