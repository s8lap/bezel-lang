//! case: s17_14_6301
//! doc: spec
//! section: 17.14
//! title: a verbatim string is admitted as a const initializer
//! rule: a literal, excluding interpolated strings: integer, floating-point, and character literals, string literals, `true`, `false`, `null` (A.8)
//! cites: 17.14, 18.6
//! expect: run
//! stdout: a\b
//! notes: rvm-11348 probes/g0_verbatim_const.bzl.
//!   Appendix A's `StringLiteral ::= '"' StringContent* '"' | '@"' VerbatimContent* '"'` makes the verbatim form a string literal, and §18.6's "A `@` prefix suppresses escape processing" gives it the value `a\b`; §17.14 admits a string literal as a constant expression, so the class-level `const` initializer is one.

module Conf;
import System;
public class K
  public const A: string := @"a\b";
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.A}");
    return 0;
  end Main;
end Program;
