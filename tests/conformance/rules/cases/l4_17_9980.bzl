//! case: l4_17_9980
//! doc: stdlib
//! section: 4.17
//! title: a SortedDictionary keyed by a class orders by the CompareTo taking the class, int overload first
//! rule: public pure readonly property FirstKey: K;         // least key; InvalidOperationException if empty
//! cites: 4.17, 2.8, 11.2, 14.2
//! expect: run
//! stdout: 3 1
//! issue: 9974
//! notes: Harvested from the #9974 review (rev-m20m26m28, probe admit_sorteddictionary_class_int_overload_first).
//!   Same ordering as l4_18_9980: the least key under `CompareTo(other: C)` is the one with the
//!   greatest V.
module Conf;
// trace: keys V = 1, 3, 2; x is less than y when y.V - x.V < 0, i.e. x.V > y.V; the least key (FirstKey)
// trace: is V = 3 and the greatest (LastKey) is V = 1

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
    using var d := new SortedDictionary<C, int>();
    using var x1 := new C(1);
    using var x3 := new C(3);
    using var x2 := new C(2);
    d.Add(x1, 10);
    d.Add(x3, 30);
    d.Add(x2, 20);
    Console.WriteLine(d.FirstKey.V.ToString() + " " + d.LastKey.V.ToString());
  end Main;
end Program;
