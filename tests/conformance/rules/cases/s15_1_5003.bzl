//! case: s15_1_5003
//! doc: spec
//! section: 15.1
//! title: a three-element literal is admitted at an inline-array parameter's default value
//! rule: The list must contain exactly N elements; mismatch is a compile
//!   error.
//! cites: 15.1, 15.4
//! expect: run
//! stdout: 1
//! notes: the accepting twin of s15_1_5001; r49-m37-10940
//!   corpus-candidates/e08_empty_inline_default.bzl is the reject half.
module Conf;
import System;
public class Program
  public static method Take(a: [3]int := [1, 2, 3]): int
    return a[0];
  end Take;
  public static method Main(): int
    Console.WriteLine(Take());
    return 0;
  end Main;
end Program;
