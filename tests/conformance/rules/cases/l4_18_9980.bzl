//! case: l4_18_9980
//! doc: stdlib
//! section: 4.18
//! title: a SortedSet of a class orders by the CompareTo taking the class, int overload first
//! rule: public pure readonly property First: T;            // least; InvalidOperationException if empty
//! cites: 4.18, 2.8, 11.2, 14.2
//! expect: run
//! stdout: 3 1 3
//! issue: 9974
//! notes: Harvested from the #9974 review (rev-m20m26m28, probe admit_sortedset_class_int_overload_first).
//!   `CompareTo(other: int)` is declared first and returns 0, so a comparator that takes the first
//!   CompareTo by name would see every pair as equal and keep one element. The ordering is the
//!   `IComparable<C>` one, `CompareTo(other: C)`, which returns other.V - this.V: the LEAST element is
//!   the one with the greatest V.
module Conf;
// trace: elements V = 1, 3, 2; x is less than y when x.CompareTo(y) < 0, i.e. y.V - x.V < 0, i.e.
// trace: x.V > y.V. So the least (First) is V = 3, the greatest (Last) is V = 1 and Count is 3

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: C): int => other.V - this.V;
end C;

public class Program
  public static method Main()
    using var ss := new SortedSet<C>();
    using var x1 := new C(1);
    using var x3 := new C(3);
    using var x2 := new C(2);
    ss.Add(x1);
    ss.Add(x3);
    ss.Add(x2);
    Console.WriteLine(ss.First.V.ToString() + " " + ss.Last.V.ToString() + " " + ss.Count.ToString());
  end Main;
end Program;
