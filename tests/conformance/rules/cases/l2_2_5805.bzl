//! case: l2_2_5805
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over a record implementing IComparable at explicit and inferred T
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//!   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! output: 1
//!   2
//!   1
//! notes: Money lists IComparable<Money> and declares CompareTo (14.2 rule 2), so it
//!   satisfies the bound at <Money> and at the inferred T. With m1 = 1 and
//!   m2 = 2: Min<Money>(m1, m2): 1 - 2 <= 0, a = m1, V = 1. Max<Money>(m1,
//!   m2): -1 >= 0 fails, b = m2, V = 2. Min(m1, m2): V = 1.
module Conf;
public record Money(V: int): IComparable<Money>
  public method CompareTo(other: Money): int => this.V - other.V;
end Money;
public class Program
  public static method Main(): int
    var m1 := new Money(1);
    var m2 := new Money(2);
    Console.WriteLine(Math.Min<Money>(m1, m2).V.ToString());
    Console.WriteLine(Math.Max<Money>(m1, m2).V.ToString());
    Console.WriteLine(Math.Min(m1, m2).V.ToString());
    return 0;
  end Main;
end Program;
