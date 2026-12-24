//! case: s15_1_5001
//! doc: spec
//! section: 15.1
//! title: an empty literal at an inline-array parameter's default value is rejected
//! rule: The list must contain exactly N elements; mismatch is a compile
//!   error.
//! cites: 15.1, 15.4
//! expect: reject
//! diagnostic: exactly
//! notes: r49-m37-10940 corpus-candidates/e08_empty_inline_default.bzl. The
//!   default-value position is not among the positions §15.1's cases cover
//!   (a local, a parameter, a return, a field).
module Conf;
import System;
public class Program
  public static method Take(a: [3]int := []): int
    return a[0];
  end Take;
  public static method Main(): int
    Console.WriteLine(Take());
    return 0;
  end Main;
end Program;
