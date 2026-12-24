//! case: s4_2_5002
//! doc: spec
//! section: 4.2
//! title: an unsuffixed literal beyond int's range is not admitted at an int element type
//! rule: An integer literal without a suffix has type `int` if it fits in
//!   `int`'s range; otherwise it is a target-typed integer constant (below) and
//!   needs a written integer target or a suffix. … Target-typed integer
//!   constants. An unsuffixed integer literal … whose value exceeds `int`'s
//!   range has no standalone type: it is an integer compile-time constant
//!   (§17.14) admitted exactly where §5.1's constant narrowing admits one — at
//!   a declared integer target whose range contains it, taking that target's
//!   type, …
//! cites: 4.2, 5.1, 15.4
//! expect: reject
//! diagnostic: suffix
//! notes: `int` is a written integer target, but its range does not contain the
//!   value, so the constant is admitted nowhere; r49-m37-10940
//!   corpus-candidates/b03_array_int_over.bzl.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<int> := [3_000_000_000];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
