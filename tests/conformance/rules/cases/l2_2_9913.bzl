//! case: l2_2_9913
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Max over a class with an int CompareTo declared first and a C? CompareTo after it
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a`
//!   when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 2.8, 11.2, 14.2
//! expect: run
//! stdout: 2 0
//! issue: 9991
//! notes: Harvested from the #9991 review (rev2-c21 probe k08_class_int_CN; written fresh from stdlib 2.2).
//!   The foreign `CompareTo(other: int)` is declared first; the interface member is the one taking C
//!   (here through the C? widening of 11.2), so it alone orders the call. Same reversed order as
//!   l2_2_9912.
module Conf;
// trace: as l2_2_9912: c0.CompareTo(c1) = other.V - this.V = 2 - 0 = 2, so Min is c1 (V 2) and Max is c0 (V 0);
// trace: the int overload returns 0 and is not the IComparable<C> member

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: int): int => 0;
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
