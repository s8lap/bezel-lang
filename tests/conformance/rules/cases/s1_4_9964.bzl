//! case: s1_4_9964
//! doc: spec
//! section: 1.4
//! title: `closed` as a record field name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1
//! expect: reject
//! diagnostic: reserved word
//! notes: Harvested from the #10147 review (rev-c67a); the accepting twin is `public count: int;` in the same shape,
//!   which compiles. The word is in B.1's unconditionally reserved list.
module Conf;

public record C
  public closed: int;
end C;
