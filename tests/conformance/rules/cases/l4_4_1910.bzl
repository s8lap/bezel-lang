//! case: l4_4_1910
//! doc: stdlib
//! section: 4.4
//! title: Array<Item2>.Sort() is admitted for a class that reaches IComparable<Item2> through a generic base
//! rule: public method Sort() where T: IComparable<T>;
//! cites: 4.4, 14.2, 14.1, 2.8
//! expect: run
//! output: 1
//!   2
//!   3
//! issue: 10020
//! notes: Harvested from the #10020 review (rev-m33; written fresh from 14.2). 14.2's Interface
//!   conformance rule 1: a class conforms to I when it lists I in its inheritance clause or inherits
//!   from a class which conforms to I, the implementation being direct or inherited. B2<T> lists
//!   IComparable<T>, so B2<Item2> conforms to IComparable<Item2> (14.1: the base clause is an
//!   instantiation site that substitutes Item2 for T), and Item2 conforms through it. The order is
//!   B2<Item2>.CompareTo, which forwards to the virtual Cmp that Item2 overrides, so it reads the
//!   compared element's own A. Sibling cases: l4_4_1911 (Sorted), l4_4_1912 (direct), l4_4_1915 (reject).
module Conf;
// trace: Cmp(other) = A - other.A, so x precedes y when x.A < y.A: ascending A. Elements 3, 1, 2 sort to 1, 2, 3

public class B2<T>: IComparable<T>
  public virtual method Cmp(other: T): int => 0;
  public method CompareTo(other: T): int => Cmp(other);
end B2;

public class Item2: B2<Item2>
  public A: int;
  public constructor(a: int)
    A := a;
  end constructor;
  public override method Cmp(other: Item2): int => A - other.A;
end Item2;

public class Program
  public static method Main()
    using var i3 := new Item2(3);
    using var i1 := new Item2(1);
    using var i2 := new Item2(2);
    using var a := new Array<Item2>(3, i3);
    a[0] := i3;
    a[1] := i1;
    a[2] := i2;
    a.Sort();
    Console.WriteLine(a[0].A.ToString());
    Console.WriteLine(a[1].A.ToString());
    Console.WriteLine(a[2].A.ToString());
  end Main;
end Program;
