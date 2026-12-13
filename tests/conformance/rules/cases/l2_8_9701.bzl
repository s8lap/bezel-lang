//! case: l2_8_9701
//! doc: stdlib
//! section: 2.8
//! title: a decimal compared through the IComparable interface returns a negative number when smaller
//! rule: `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number if
//!   `a > b`.
//! cites: 2.8, 9.3, 12.9
//! expect: run
//! stdout: neg
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe N2_iface_decimal_compare).
module Conf;
// trace: `Decimal` is declared `IComparable<decimal>` (stdlib 9.3), so the assignment of `d` to an `IComparable<decimal>` variable is admitted and the call dispatches to the same member. `a.CompareTo(b)` returns a negative number if `a < b` (2.8); `a` is 12.5m and `b` is 13.5m, so the smaller operand gives a negative result and the sign test yields `neg`. The stdlib fixes the sign only, so the case observes the sign and not the magnitude.
public class Prog
  public static method Main()
    var d: decimal := 12.5m;
    var c: IComparable<decimal> := d;
    var r := c.CompareTo(13.5m);
    Console.WriteLine((if r < 0 then "neg" elif r = 0 then "eq" else "pos"));
  end Main;
end Prog;
