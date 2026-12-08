//! case: l2_2_5801
//! doc: stdlib
//! section: 2.2
//! title: Math.Min, Max and Clamp at an explicit int type argument return the ordered operand
//! rule: `Clamp(value, low, high)` returns `low` when `value` compares less than
//!   `low`, `high` when it compares greater than `high`, and `value`
//!   otherwise.
//! cites: 2.2, 14.2, 14.5
//! expect: run
//! output: 1
//!   2
//!   3
//!   1
//!   2
//! notes: int conforms to IComparable<int> through its stdlib declaration (14.2 rule
//!   5), so the explicit list <int> binds T and the bound holds (14.5: a
//!   full explicit list binds, no inference). Min<int>(1, 2):
//!   1.CompareTo(2) <= 0 gives a = 1. Max<int>(1, 2): 1 >= 2 fails, b = 2.
//!   Clamp<int>(5, 1, 3): 5 compares greater than high 3, so 3.
//!   Clamp<int>(0, 1, 3): less than low, so 1. Clamp<int>(2, 1, 3): value,
//!   2.
module Conf;
public class Program
  public static method Main(): int
    Console.WriteLine(Math.Min<int>(1, 2).ToString());
    Console.WriteLine(Math.Max<int>(1, 2).ToString());
    Console.WriteLine(Math.Clamp<int>(5, 1, 3).ToString());
    Console.WriteLine(Math.Clamp<int>(0, 1, 3).ToString());
    Console.WriteLine(Math.Clamp<int>(2, 1, 3).ToString());
    return 0;
  end Main;
end Program;
