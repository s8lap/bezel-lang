//! case: s6_4_6301
//! doc: spec
//! section: 6.4
//! title: a decimal division in a const initializer folds as at run time
//! rule: So `1m / 3m` is `0.3333333333333333333333333333`, `2m / 3m` is `0.6666666666666666666666666667`, `100m / 7m` is `14.285714285714285714285714286`, and `decimal.MaxValue / 10m` is `7922816251426433759354395033.5`.
//! cites: 6.4, 17.14
//! expect: run
//! stdout: 14.285714285714285714285714286
//! notes: rvm-11348 probes/g1_decimal_scale.bzl.
//!   §6.4 gives the exact value of `100m / 7m`, and §17.14 admits the binary arithmetic on constant operands, so the constant initializer carries that value; stdlib §9.3 renders a decimal with no trailing zeros, and the value has none.

module Conf;
import System;
public class K
  public const C: decimal := 100m / 7m;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.C}");
    return 0;
  end Main;
end Program;
