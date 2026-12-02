//! case: s1_4_9940
//! doc: spec
//! section: 1.4
//! title: a reserved word as a field name is refused
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4
//! expect: reject
//! diagnostic: reserved
//! issue: 10101
//! notes: Harvested from the rev-m63 (#10101) review; isolated so the reserved word is the ONLY defect (the unclosed-tail recovery count is the fix's observable and the corpus cannot gate it). Twin: the same class with the field named o compiles.
module Conf;
// trace: `out` is a reserved word (Appendix B.1), so it cannot name the field (1.4). Renaming it to o leaves a valid class.
public class C
  public out: int;
end C;
