//! case: s14_2_9909
//! doc: spec
//! section: 14.2
//! title: a function type is admitted at an unbounded type parameter
//! rule: Any type, nullable or not. T is treated conservatively as possibly nullable.
//! cites: 14.2
//! expect: accept
//! issue: 10104
//! notes: Harvested from rev-m88 (#10104) (h14). 
module Conf;
// trace: Box's T carries no constraint, which accepts any type; a function type is a type, so Box<(int) -> int> is admitted. (A fix rejecting function types at a user-interface bound must not touch the unbounded case.)

public class Box<T>
end Box;

public class Use
  private _r: Box<(int) -> int>?;
end Use;
