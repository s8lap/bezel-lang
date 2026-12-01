//! case: l4_4_9935
//! doc: stdlib
//! section: 4.4
//! title: Array.Sorted over a class uses the CompareTo taking the class, Object overload first
//! rule: for a concrete element type the natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 2.8, 11.2, 14.2, 22.6
//! expect: run
//! stdout: 210
//! issue: 9974
//! notes: Harvested from the #9974 review (rev-m20m26m28, probe admit_class_object_overload_first_sorted).
//!   Fix boundary: the Object overload is declared FIRST, so a comparator that takes the first CompareTo
//!   by name picks `CompareTo(other: Object)`, which returns 0 and leaves the order unchanged ("021").
//!   Only `CompareTo(other: C)` matches `IComparable<C>.CompareTo` (spec 11.2). It returns
//!   other.V - this.V, so ascending order is V = 2, 1, 0. Class twin of l4_4_9933 (a record).
module Conf;
// trace: elements V = 0, 2, 1; x precedes y when x.CompareTo(y) < 0, i.e. y.V - x.V < 0, i.e. x.V > y.V;
// trace: so the sorted order is 2, 1, 0 and the line is "210"

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: Object): int => 0;
  public method CompareTo(other: C): int => other.V - this.V;
end C;

public class Program
  public static method Main()
    using var c0 := new C(0);
    using var c1 := new C(2);
    using var c2 := new C(1);
    using var a := new Array<C>(3, c0);
    a[0] := c0;
    a[1] := c1;
    a[2] := c2;
    using var s := a.Sorted();
    Console.WriteLine(s[0].V.ToString() + s[1].V.ToString() + s[2].V.ToString());
  end Main;
end Program;
