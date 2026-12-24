//! case: s4_2_5001
//! doc: spec
//! section: 4.2
//! title: an unsuffixed literal beyond int's range takes the collection element's declared type
//! rule: Target-typed integer constants. An unsuffixed integer literal
//!   (decimal, hexadecimal, or binary spelling alike) whose value exceeds
//!   `int`'s range has no standalone type: it is an integer compile-time
//!   constant (§17.14) admitted exactly where §5.1's constant narrowing admits
//!   one — at a declared integer target whose range contains it, taking that
//!   target's type, … and the two component-typed sites beside the family that
//!   §5.1 names, a collection-literal element and an enum constant value
//!   (§10.2) …
//! cites: 4.2, 5.1, 15.4
//! expect: run
//! stdout: 3000000000
//! notes: the collection-literal element site of the target-typed constant;
//!   r49-m37-10940 corpus-candidates/c06_array_long_L.bzl is the suffixed
//!   spelling of the same value.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<long> := [3_000_000_000];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
