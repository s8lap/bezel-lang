//! case: s16_4_6463
//! doc: spec
//! section: 16.4
//! title: a with replacing a range Step by nonzero constants keeps the new stride
//! rule: A step of zero is rejected at construction: a literal (or constant-folded)
//!   step of zero is a compile error at the range expression, and evaluating a
//!   range expression whose computed step is zero raises `OverflowException` at
//!   the expression. A `with` over a range
//!   ([§9.5](#sec-non-destructive-update-with)) makes the same check on a `Step`
//!   it replaces
//! cites: 9.5
//! expect: run
//! stdout: 2 3 1
//! notes: rv-10870 p/accepting twin of rz_w_*
module Conf;
import System;
public class Program
  public static method Main(): int
    const kl := 3 - 1;
    var r := 0..10;
    var a := r with(Step := kl);
    var b := r with(Step := 7 mod 4);
    var c := r with(Step := 4 - 3);
    Console.WriteLine($"{a.Step} {b.Step} {c.Step}");
    return 0;
  end Main;
end Program;
