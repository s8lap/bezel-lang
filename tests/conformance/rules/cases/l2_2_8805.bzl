//! case: l2_2_8805
//! doc: stdlib
//! section: 2.2
//! title: Math.Min inside a generic body bounded by IComparable<T>, explicit
//!   and inferred
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! output: 2
//!   x
//! issue: 10442
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m23_admit_tparam).
module Conf;
// trace: T: IComparable<T> satisfies Min bound T: IComparable<T>. M<int>(3, 2): 3.CompareTo(2) > 0, so b = 2. M2<string>("x", "y"): "x".CompareTo("y") < 0 <= 0, so a = "x". Output lines: 2, x.

public class W
  public static method M<T>(a: T, b: T): T where T: IComparable<T>
    return Math.Min<T>(a, b);
  end M;
  public static method M2<T>(a: T, b: T): T where T: IComparable<T>
    return Math.Min(a, b);
  end M2;
end W;
public class Program
  public static method Main()
    Console.WriteLine(W.M<int>(3, 2));
    Console.WriteLine(W.M2<string>("x", "y"));
  end Main;
end Program;
