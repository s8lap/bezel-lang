//! case: s22_3_7057
//! doc: spec
//! section: 22.3
//! title: a `ref` argument that names no storage location is refused
//! rule: A `ref` or `out` argument must be an assignable storage location — the §17.6
//!   lvalue categories: a mutable local variable, a parameter
//! cites: 22.3, 17.6
//! expect: reject
//! diagnostic: must be an assignable storage location
//! issue: 9984
//! notes: Harvested from the #9984 review's `ref`/`out` family (§22.3). The
//!   argument is a literal, so it names no storage location; a `ref` parameter
//!   aliases the caller's location, so the argument must be one. The accepting
//!   twin names a local, which is an assignable storage location.
module Conf;
import System;
public class Program
  public static method Bump(ref x: int) => x := x + 1;
  public static method Main(): int
    Bump(ref 5);
    return 0;
  end Main;
end Program;
