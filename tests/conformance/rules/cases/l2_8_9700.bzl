//! case: l2_8_9700
//! doc: stdlib
//! section: 2.8
//! title: a decimal's CompareTo returns a negative number when it is the smaller operand
//! rule: `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number if
//!   `a > b`.
//! cites: 2.8, 9.3
//! expect: run
//! stdout: neg
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe N1_direct_decimal_compare).
module Conf;
// trace: `Decimal` declares `CompareTo(other: decimal): int` (stdlib 9.3) and `a.CompareTo(b)` returns a negative number if `a < b` (2.8). Here `a` is 12.5m and `b` is 13.5m, and 12.5m is the smaller, so the result is negative and the sign test yields `neg`. The stdlib fixes the sign only, so the case observes the sign and not the magnitude.
public class Prog
  public static method Main()
    var d: decimal := 12.5m;
    var c := d.CompareTo(13.5m);
    Console.WriteLine((if c < 0 then "neg" elif c = 0 then "eq" else "pos"));
  end Main;
end Prog;
