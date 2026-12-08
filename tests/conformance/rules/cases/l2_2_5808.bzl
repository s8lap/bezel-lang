//! case: l2_2_5808
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over a generic class at explicit and inferred type arguments
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//!   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2, 14.5
//! expect: run
//! output: 2
//!   2
//!   4
//! notes: Box<U> lists IComparable<Box<U>>, so Box<int> conforms to
//!   IComparable<Box<int>> (14.2 rule 1) and satisfies the bound at the
//!   written <Box<int>> and at the inferred T. K: b1 = 2, b2 = 4.
//!   Min<Box<int>>(b1, b2): 2 - 4 <= 0, a, K = 2. Min(b1, b2): K = 2.
//!   Max<Box<int>>(b1, b2): -2 >= 0 fails, b2, K = 4.
module Conf;
public class Box<U>: IComparable<Box<U>>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Box<U>): int => this.K - other.K;
end Box;
public class Program
  public static method Main(): int
    using var b1 := new Box<int>(2);
    using var b2 := new Box<int>(4);
    Console.WriteLine(Math.Min<Box<int>>(b1, b2).K.ToString());
    Console.WriteLine(Math.Min(b1, b2).K.ToString());
    Console.WriteLine(Math.Max<Box<int>>(b1, b2).K.ToString());
    return 0;
  end Main;
end Program;
