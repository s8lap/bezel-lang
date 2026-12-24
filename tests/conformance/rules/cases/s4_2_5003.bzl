//! case: s4_2_5003
//! doc: spec
//! section: 4.2
//! title: the long.MinValue magnitude is admitted at a collection element as unary minus's operand
//! rule: Boundary carve-out. The decimal literal of magnitude 2³¹ (unsuffixed)
//!   or 2⁶³ (`L`-suffixed) is admitted only as the immediate operand of unary
//!   `-`, denoting `int.MinValue` / `long.MinValue` respectively
//!   (`-2147483648`, `-9223372036854775808L`); anywhere else those magnitudes
//!   remain errors.
//! cites: 4.2, 5.1, 15.4
//! expect: run
//! stdout: -9223372036854775808
//! notes: the L-suffixed twin of r49-m37-10940
//!   corpus-candidates/b09_array_long_negmin.bzl, which writes the magnitude
//!   unsuffixed and is therefore outside the carve-out.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Array<long> := [-9223372036854775808L];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
