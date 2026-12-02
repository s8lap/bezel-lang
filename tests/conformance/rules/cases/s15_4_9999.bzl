//! case: s15_4_9999
//! doc: spec
//! section: 15.4
//! title: a dictionary literal with a T-typed key at Dictionary<U, int> is rejected
//! rule: the sub-expression left of the colon is the key (type `K`)
//! cites: 15.4, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10085
//! notes: Harvested by R44 h09 from the c32c review probe; verdict traced from the cited sentence.
module Conf;
// trace: Target owned Dictionary<U, int>: the key position has type U. The key expression t has type T; T does not convert to U (no constraint relates them), so the literal is ill-typed at the key.

public class Util
  public static method F<T, U>(t: T, u: U): owned Dictionary<U, int> => [t: 1];
end Util;
