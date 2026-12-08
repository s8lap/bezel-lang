//! case: l2_2_8801
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over two TimeSpan values returns the smaller by
//!   TimeSpan.CompareTo
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: 0
//! issue: 10442
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m23_admit_ts_min).
module Conf;
// trace: TimeSpan conforms to IComparable<TimeSpan> (stdlib 2.x declaration; CompareTo is tick order). Zero is FromTicks(0), MaxValue is FromTicks(long.MaxValue). Zero.CompareTo(MaxValue) < 0 <= 0, so Min returns a = Zero, whose Ticks is 0.

public class Program
  public static method Main()
    Console.WriteLine(Math.Min(TimeSpan.Zero, TimeSpan.MaxValue).Ticks);
  end Main;
end Program;
