//! case: s15_4_5001
//! doc: spec
//! section: 15.4
//! title: the empty literal is rejected at a non-collection target type
//! rule: Empty literals. The empty literal `[]` is admitted for every
//!   collection target listed above (every collection type has a well-defined
//!   empty value) but is always rejected for inline arrays (a literal must
//!   supply exactly N ≥ 1 elements, §15.1), and is rejected when no target
//!   type is determinable. … An empty literal in a non-collection or
//!   undeterminable context is the usual "cannot infer target type" compile
//!   error.
//! cites: 15.4
//! expect: reject
//! diagnostic: collection target
//! notes: r49-m37-10940 corpus-candidates/e06_empty_int_target.bzl. The target
//!   here is determinable but is not a collection, the second half of the
//!   sentence; s15_4_0001 covers the undeterminable half.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: int := [];
    Console.WriteLine(a);
    return 0;
  end Main;
end Program;
