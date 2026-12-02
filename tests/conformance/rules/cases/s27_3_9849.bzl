//! case: s27_3_9849
//! doc: spec
//! section: 27.3
//! title: an expression-bodied method returning a lambda whose body is T at a () -> T slot is admitted
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 22.2
//! expect: accept
//! issue: 10085
//! notes: Harvested by R44 h09 from the c32d review probe; verdict traced from the cited sentence.
module Conf;
// trace: G<T>(t: T): () -> T => lambda() => t: the inferred return type T equals the target's return slot T (identity). Nothing else in the file is rejectable.

public class Util
  public static method G<T>(t: T): () -> T => lambda() => t;
end Util;
