//! case: s27_3_9850
//! doc: spec
//! section: 27.3
//! title: a lambda whose body is T at a () -> U slot is admitted under where T: U
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 14.2
//! expect: accept
//! issue: 10085
//! notes: Harvested by R44 h09 from the c32e review probe; verdict traced from the cited sentence.
module Conf;
// trace: `where T: U` makes a T-typed value usable in any U-typed position, so the inferred return type T converts to the return slot U. Twin of c32a, which lacks the bound.

public class Util
  public static method G<T, U>(t: T): () -> U where T: U => lambda() => t;
end Util;
