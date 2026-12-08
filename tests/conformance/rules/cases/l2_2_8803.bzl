//! case: l2_2_8803
//! doc: stdlib
//! section: 2.2
//! title: Math.Max over two double values returns the larger by
//!   Double.CompareTo
//! rule: `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: 2.5
//! issue: 10442
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m23_admit_dbl_max).
module Conf;
// trace: double conforms to IComparable<double>. 1.5.CompareTo(2.5) < 0, so a.CompareTo(b) >= 0 is false and Max returns b = 2.5, rendered by the shortest round-trip form as 2.5.

public class Program
  public static method Main()
    Console.WriteLine(Math.Max(1.5, 2.5));
  end Main;
end Program;
