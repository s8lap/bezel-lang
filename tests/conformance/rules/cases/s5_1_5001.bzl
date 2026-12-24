//! case: s5_1_5001
//! doc: spec
//! section: 5.1
//! title: a constant that does not fit the element type's range is rejected at a collection-literal element
//! rule: A constant whose value does not fit the target's range is a compile
//!   error at the conversion site — never a silent truncation. Constant
//!   narrowing applies at every position where this section's implicit
//!   conversions apply — there is no position carve-out: …
//!   collection-literal elements (§15.4) …
//! cites: 5.1, 15.4
//! expect: reject
//! diagnostic: does not fit
//! notes: r49-m37-10940 corpus-candidates/b01_array_byte_over.bzl, with the
//!   literal reduced to a value that fits int so that the single error ground
//!   is the narrowing at the element, not the out-of-int literal.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<byte> := [300];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
