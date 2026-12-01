//! case: l2_2_9911
//! doc: stdlib
//! section: 2.2
//! title: Math.Min, Max and Clamp over a record use the CompareTo taking the record, int overload first
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a`
//!   when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 2.8, 14.2
//! expect: run
//! stdout: 5 1 3 5
//! issue: 9991
//! notes: Harvested from the #9991 review (rev2-c21 / rev3-c21; written fresh from stdlib 2.2). The
//!   issue's shape: a record whose `CompareTo(other: int)` is declared BEFORE the
//!   `CompareTo(other: R)` that satisfies IComparable<R> (2.8), at Math.Max, Math.Min and Math.Clamp.
//!   The comparison the rule names is the interface member, so the int overload plays no part.
//!   Clamp's rule: low when value compares less than low, high when greater than high, else value.
module Conf;
// trace: CompareTo(R) = this.V - other.V. Max(a=1, b=5): 1-5 = -4 is not >= 0, so b = 5. Min(1, 5): -4 <= 0,
// trace: so a = 1. Clamp(3, 1, 5): 3 is neither less than 1 nor greater than 5, so 3. Clamp(9, 1, 5): 9 > 5,
// trace: so high = 5. The line is "5 1 3 5"

public record R(V: int): IComparable<R>
  public method CompareTo(other: int): int
    return 0;
  end CompareTo;

  public method CompareTo(other: R): int
    return V - other.V;
  end CompareTo;
end R;

public class Program
  public static method Main()
    var a := new R(1);
    var b := new R(5);
    var c := new R(3);
    var d := new R(9);
    Console.WriteLine(Math.Max(a, b).V.ToString() + " " + Math.Min(a, b).V.ToString() + " " + Math.Clamp(c, a, b).V.ToString() + " " + Math.Clamp(d, a, b).V.ToString());
  end Main;
end Program;
