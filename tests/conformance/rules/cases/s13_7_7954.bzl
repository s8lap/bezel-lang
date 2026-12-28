//! case: s13_7_7954
//! doc: spec
//! section: 13.7
//! title: an internal choice may have an internal type as a payload field
//! rule: It covers the parameters of constructors and operators, the positional fields of a
//!   record and the payload fields of a choice in the same way.
//! cites: 13.7
//! expect: quiet
//! issue: 11613
module Conf;

class Hidden
end Hidden;

interface IHidden
  method Go(): int;
end IHidden;

choice Slot
  Full(h: Hidden),
  Empty;
end Slot;
