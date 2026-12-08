//! case: l2_2_5804
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over an enum implementing IComparable at explicit and inferred T
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//!   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2, 10.5
//! expect: run
//! output: 0
//!   1
//! notes: Lvl lists IComparable<Lvl> and declares CompareTo (14.2 rule 4), so it
//!   satisfies the bound at the written <Lvl> and at the inferred T. Lo =
//!   0, Hi = 1. Min<Lvl>(Hi, Lo): Hi.CompareTo(Lo) = 1 > 0, so b = Lo, int
//!   = 0. Max(Lo, Hi): Lo.CompareTo(Hi) = -1, not >= 0, so b = Hi, int = 1.
module Conf;
public enum Lvl: IComparable<Lvl>
  Lo, Hi;
  public method CompareTo(other: Lvl): int => int(this) - int(other);
end Lvl;
public class Program
  public static method Main(): int
    Console.WriteLine(int(Math.Min<Lvl>(Lvl.Hi, Lvl.Lo)).ToString());
    Console.WriteLine(int(Math.Max(Lvl.Lo, Lvl.Hi)).ToString());
    return 0;
  end Main;
end Program;
