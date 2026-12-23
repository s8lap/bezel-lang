//! case: s16_4_6467
//! doc: spec
//! section: 16.4
//! title: a with may set a zero Step field on a user record, which is not a range
//! rule: A step of zero is rejected at construction: a literal (or constant-folded)
//!   step of zero is a compile error at the range expression, and evaluating a
//!   range expression whose computed step is zero raises `OverflowException` at
//!   the expression. A `with` over a range
//!   ([§9.5](#sec-non-destructive-update-with)) makes the same check on a `Step`
//!   it replaces
//! cites: 9.5
//! expect: run
//! stdout: 0 5
//! notes: rv-10870 p/wgen2 control (no generic)
module Conf;
import System;
public record U(Step: int, X: int);
public class Program
  public static method Main(): int
    var u := new U(4, 5) with(Step := 0);
    Console.WriteLine($"{u.Step} {u.X}");
    return 0;
  end Main;
end Program;
