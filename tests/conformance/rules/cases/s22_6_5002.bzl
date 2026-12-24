//! case: s22_6_5002
//! doc: spec
//! section: 22.6
//! title: two candidates whose element types both admit the literal make the call ambiguous
//! rule: For a single argument position, one candidate is better than another
//!   when the better candidate requires no implicit conversion (the argument's
//!   static type matches the parameter type exactly) and the other requires an
//!   implicit conversion. An exact match is the only relation that distinguishes
//!   one applicable candidate from another at an argument position; two
//!   candidates that both require an implicit conversion at the same position
//!   are equally ranked there, regardless of which conversion each uses. …
//!   `M(a: Animal)` versus `M(o: Object)` on a `Dog` argument is ambiguous —
//!   neither candidate is exact — and the caller upcasts explicitly.
//! cites: 22.6, 5.1
//! expect: reject
//! diagnostic: ambiguous
//! notes: the constant narrows to `uint` and to `long` alike, so both
//!   candidates are applicable and neither is exact (§5.1 grades the narrowing
//!   as a conversion, never as an exact match); the accepting twin is
//!   s22_6_5001, the same call with one candidate. r49-m37-10940
//!   corpus-candidates/r3_05_nested_array_two_holders_refused.bzl.
module Conf;
import System;
public class Program
  public static method F(x: Array<Array<uint>>): string
    Console.WriteLine(x[0][0]);
    return "Fu";
  end F;
  public static method F(x: Array<Array<long>>): string
    Console.WriteLine(x[0][0]);
    return "Fl";
  end F;
  public static method Main(): int
    Console.WriteLine(F([[3000000000]]));
    return 0;
  end Main;
end Program;
