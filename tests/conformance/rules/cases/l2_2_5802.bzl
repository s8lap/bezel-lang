//! case: l2_2_5802
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max at explicit long, double, float and uint type arguments
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//!   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2, 14.5
//! expect: run
//! output: 3
//!   2.5
//!   1.5
//!   7
//! notes: Each primitive conforms to IComparable<Self> through its stdlib declaration
//!   (14.2 rule 5; stdlib 2.8: at its own type only, which is the type
//!   written). Min<long>(5L, 3L): 5 <= 3 fails, b = 3. Max<double>(1.5,
//!   2.5): 1.5 >= 2.5 fails, b = 2.5, rendered shortest as 2.5.
//!   Min<float>(2.5f, 1.5f): b = 1.5. Max<uint>(7u, 2u): 7 >= 2, a = 7.
module Conf;
public class Program
  public static method Main(): int
    Console.WriteLine(Math.Min<long>(5L, 3L).ToString());
    Console.WriteLine(Math.Max<double>(1.5, 2.5).ToString());
    Console.WriteLine(Math.Min<float>(2.5f, 1.5f).ToString());
    Console.WriteLine(Math.Max<uint>(7u, 2u).ToString());
    return 0;
  end Main;
end Program;
