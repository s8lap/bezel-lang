//! case: s15_1_5002
//! doc: spec
//! section: 15.1
//! title: an empty literal in a lambda body at an inline-array return type is rejected
//! rule: The list must contain exactly N elements; mismatch is a compile
//!   error.
//! cites: 15.1, 15.4
//! expect: reject
//! diagnostic: exactly
//! notes: r49-m37-10940 corpus-candidates/e09_empty_inline_lambda.bzl.
module Conf;
import System;
public class Program
  public static method Main(): int
    var f: (() -> [3]int) := lambda() => [];
    Console.WriteLine(f()[0]);
    return 0;
  end Main;
end Program;
