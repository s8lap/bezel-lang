//! case: s27_3_9848
//! doc: spec
//! section: 27.3
//! title: an expression-bodied method returning a lambda whose body is T at a () -> U slot is rejected
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 22.2
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10085
//! notes: Harvested by R44 h09 from the c32a review probe; verdict traced from the cited sentence.
module Conf;
// trace: G<T, U>(t: T): () -> U => lambda() => t: the lambda's inferred return type is T and the target's return slot is U. T neither equals U nor converts to it (no constraint relates them), so the lambda is a compile error at the position. Twin c32d uses () -> T.

public class Util
  public static method G<T, U>(t: T): () -> U => lambda() => t;
end Util;
