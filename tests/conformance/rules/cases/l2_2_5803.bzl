//! case: l2_2_5803
//! doc: stdlib
//! section: 2.2
//! title: Math.Min, Max and Clamp at explicit string and char type arguments
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//!   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2, 14.5
//! expect: run
//! output: a
//!   b
//!   c
//! notes: string and char conform to IComparable<Self> at their own type (stdlib 2.8,
//!   14.2 rule 5). Min<string>("b", "a"): "b" compares greater than "a", so
//!   b = "a". Max<char>('a', 'b'): 'a' >= 'b' fails, b = 'b'.
//!   Clamp<string>("m", "a", "c"): "m" compares greater than high "c", so
//!   "c".
module Conf;
public class Program
  public static method Main(): int
    Console.WriteLine(Math.Min<string>("b", "a"));
    Console.WriteLine(Math.Max<char>('a', 'b').ToString());
    Console.WriteLine(Math.Clamp<string>("m", "a", "c"));
    return 0;
  end Main;
end Program;
