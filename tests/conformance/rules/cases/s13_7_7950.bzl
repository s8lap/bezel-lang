//! case: s13_7_7950
//! doc: spec
//! section: 13.7
//! title: an internal type as a payload field of a public choice is rejected
//! rule: It covers the parameters of constructors and operators, the positional fields of a
//!   record and the payload fields of a choice in the same way.
//! cites: 13.7, 35.2
//! expect: reject
//! diagnostic: visible
//! issue: 11613
module Conf;

class Hidden
end Hidden;

interface IHidden
  method Go(): int;
end IHidden;

public choice Slot
  Full(h: Hidden),
  Empty;
end Slot;
