//! case: s16_4_6466
//! doc: spec
//! section: 16.4
//! title: a computed zero Step raises in a with over a range from another module
//! rule: A step of zero is rejected at construction: a literal (or constant-folded)
//!   step of zero is a compile error at the range expression, and evaluating a
//!   range expression whose computed step is zero raises `OverflowException` at
//!   the expression. A `with` over a range
//!   ([§9.5](#sec-non-destructive-update-with)) makes the same check on a `Step`
//!   it replaces
//! cites: 9.5
//! expect: run
//! output: OVF
//!   OVF
//!   -2
//! notes: rv-10870 p/main_r + lib_r
module App;
import System;
import LibR;
public class Program
  private static method Z(): int => 0;
  public static method Main(): int
    try var t := G.R() with(Step := Z()); Console.WriteLine($"made {t.Step}"); catch var x: OverflowException => Console.WriteLine("OVF"); end try;
    try var t := G.P with(Step := Z(), End := 4L); Console.WriteLine($"made {t.Step}"); catch var x: OverflowException => Console.WriteLine("OVF"); end try;
    Console.WriteLine($"{(G.R() with(Step := -2)).Step}");
    return 0;
  end Main;
end Program;
