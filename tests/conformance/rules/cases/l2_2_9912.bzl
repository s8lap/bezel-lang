//! case: l2_2_9912
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Max over a class whose only CompareTo takes C? order by it (the T-to-T? widening)
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a`
//!   when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 2.8, 11.2, 14.2
//! expect: run
//! stdout: 2 0
//! issue: 9991
//! notes: Harvested from the #9991 review (rev3-c21 and rev-m20m26m28, the C? Math probe; written fresh
//!   from stdlib 2.2). 11.2 lets an interface implementation declare a by-value parameter as T? where the
//!   interface declares T, so `CompareTo(other: C?)` is C's IComparable<C> witness (14.2 rule 1: the
//!   class lists the interface and declares the matching member). The ordering is reversed
//!   (other.V - this.V) so the least element is the one with the larger V.
module Conf;
// trace: c0.V = 0, c1.V = 2. c0.CompareTo(c1) = 2 - 0 = 2. Min(c0, c1): 2 <= 0 is false, so b = c1, V 2.
// trace: Max(c0, c1): 2 >= 0, so a = c0, V 0. The line is "2 0"

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: C?): int => other!.V - this.V;
end C;

public class Program
  public static method Main()
    using var c0 := new C(0);
    using var c1 := new C(2);
    var lo := Math.Min(c0, c1).V;
    var hi := Math.Max(c0, c1).V;
    Console.WriteLine(lo.ToString() + " " + hi.ToString());
  end Main;
end Program;
