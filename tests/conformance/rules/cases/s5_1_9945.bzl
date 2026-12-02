//! case: s5_1_9945
//! doc: spec
//! section: 5.1
//! title: where U: T admits a U-typed value at the T return slot
//! rule: a `T`-typed value is usable in any `U`-typed position
//! cites: 5.1, 14.2
//! expect: accept
//! issue: 8808
//! notes: Harvested by R44 h09 from the m46d review probe; verdict traced from the cited sentence.
module Conf;
// trace: `where U: T` is a type-parameter bound with subtype semantics; inside the body a U-typed value is usable in any T-typed position. The body returns u at the return slot T. Twin of m46c, whose bound runs the other way round.

public class Util
  public static method F<T, U>(t: T, u: U): T where U: T => u;
end Util;
