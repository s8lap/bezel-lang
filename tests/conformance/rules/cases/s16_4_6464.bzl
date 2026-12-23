//! case: s16_4_6464
//! doc: spec
//! section: 16.4
//! title: a computed zero Step in a with raises OverflowException on every evaluation
//! rule: A step of zero is rejected at construction: a literal (or constant-folded)
//!   step of zero is a compile error at the range expression, and evaluating a
//!   range expression whose computed step is zero raises `OverflowException` at
//!   the expression. A `with` over a range
//!   ([§9.5](#sec-non-destructive-update-with)) makes the same check on a `Step`
//!   it replaces
//! cites: 9.5
//! expect: run
//! output: sOsOsO
//!   0
//! notes: rv-10870 p/wsideeff (End removed: evaluation order with the check is not stated)
module Conf;
import System;
public class Program
  private static method Z(s: string, v: int): int
    Console.Write(s);
    return v;
  end Z;
  public static method Main(): int
    var r := 0..10;
    var made := 0;
    for var i in 0..<3 do
      try
        var t := r with(Step := Z("s", 0) * 2);
        made += 1;
      catch
        var x: OverflowException => Console.Write("O");
      end try;
    end for;
    Console.WriteLine("");
    Console.WriteLine($"{made}");
    return 0;
  end Main;
end Program;
