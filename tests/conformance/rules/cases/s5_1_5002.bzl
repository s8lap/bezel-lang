//! case: s5_1_5002
//! doc: spec
//! section: 5.1
//! title: a constant that fits the element type's range narrows at a collection-literal element
//! rule: An expression of integer type that is a compile-time constant
//!   (§17.14) implicitly converts to any integer type whose range contains its
//!   value: … `Set(level: byte)` called as `Set(3)` … are all well-typed by
//!   this rule. Constant narrowing applies at every position where this
//!   section's implicit conversions apply — there is no position carve-out: …
//!   collection-literal elements (§15.4) …
//! cites: 5.1, 15.4
//! expect: run
//! stdout: 200
//! notes: the accepting twin of s5_1_5001, the same target with a value that
//!   fits byte's range; r49-m37-10940 corpus-candidates/c08_array_byte_small.bzl.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<byte> := [200];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
