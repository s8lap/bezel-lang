//! case: s6_5_6301
//! doc: spec
//! section: 6.5
//! title: the complement of an unsigned constant is taken at the operand's own width
//! rule: Operators `&` (AND), `|` (OR), `^` (XOR), `<<` (left shift), `>>` (right shift), and unary `~` (complement) operate on the binary representation of integer values.
//! cites: 6.5, 4.2, 17.14
//! expect: run
//! stdout: 4294967295 4294967295
//! notes: rvm-11348 probes/g1_zero_uint.bzl.
//!   The complement operates on the binary representation of the operand's own type: §4.2 gives `uint` a width of 32 and a range of 0 to 4 294 967 295, so the complement of 0 over 32 bits is 4294967295. The first line prints the folded constant and the run-time value side by side.

module Conf;
import System;
public class K
  public const Z: uint := 0;
  public const C: uint := ~Z;
end K;
public class Program
  public static method Main(): int
    var z: uint := 0;
    Console.WriteLine($"{K.C} { ~z }");
    return 0;
  end Main;
end Program;
