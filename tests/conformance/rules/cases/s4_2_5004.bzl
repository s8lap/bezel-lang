//! case: s4_2_5004
//! doc: spec
//! section: 4.2
//! title: the long.MinValue magnitude away from unary minus is rejected at a collection element
//! rule: A suffixed integer literal whose value does not fit the suffix's type
//!   is a compile error (`5000000000U` exceeds `uint`'s range — write
//!   `5000000000UL`), except as the boundary carve-out below admits: literal
//!   formation is range-checked, uniformly with the target-typed constant's
//!   check against its declared target. … Boundary carve-out. The decimal
//!   literal of magnitude 2³¹ (unsuffixed) or 2⁶³ (`L`-suffixed) is admitted
//!   only as the immediate operand of unary `-`, denoting `int.MinValue` /
//!   `long.MinValue` respectively (`-2147483648`, `-9223372036854775808L`);
//!   anywhere else those magnitudes remain errors.
//! cites: 4.2, 5.1, 15.4
//! expect: reject
//! diagnostic: does not fit
//! notes: the same magnitude as s4_2_5003 with the unary `-` removed; r49-m37-10940
//!   corpus-candidates/b06_array_long_over.bzl is its unsuffixed spelling.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<long> := [9223372036854775808L];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
