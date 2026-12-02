//! case: s14_2_9910
//! doc: spec
//! section: 14.2
//! title: an inline array is admitted at an unbounded type parameter
//! rule: Any type, nullable or not. T is treated conservatively as possibly nullable.
//! cites: 14.2
//! expect: accept
//! issue: 10104
//! notes: Harvested from rev-m88 (#10104) (h14). 
module Conf;
// trace: Box's T carries no constraint, which accepts any type; an inline array is a type, so Box<[2]int> is admitted in a field position with an empty body (no operation on T).

public class Box<T>
end Box;

public class Use
  private _r: Box<[2]int>?;
end Use;
