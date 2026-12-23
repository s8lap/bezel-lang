//! case: s16_4_6462
//! doc: spec
//! section: 16.4
//! title: a with replacing a range Step by a local const equal to zero is rejected
//! rule: A step of zero is rejected at construction: a literal (or constant-folded)
//!   step of zero is a compile error at the range expression, and evaluating a
//!   range expression whose computed step is zero raises `OverflowException` at
//!   the expression. A `with` over a range
//!   ([§9.5](#sec-non-destructive-update-with)) makes the same check on a `Step`
//!   it replaces
//! cites: 9.5
//! expect: reject
//! diagnostic: Step
//! notes: rv-10870 p/rz_w_kloc
module Conf;
import System;
public class Program
  public static method Main(): int
    const kl := 3 - 3;
    var r := 0..10;
    var t := r with(Step := kl);
    Console.WriteLine($"{t.Step}");
    return 0;
  end Main;
end Program;
