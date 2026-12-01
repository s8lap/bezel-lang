//! case: l4_4_1911
//! doc: stdlib
//! section: 4.4
//! title: Array<Item2>.Sorted() is admitted for a class that reaches IComparable<Item2> through a generic base
//! rule: public method Sorted(): owned Array<T> where T: IComparable<T>;
//! cites: 4.4, 14.2, 14.1, 2.8
//! expect: run
//! output: 3 1 2
//!   1 2 3
//! issue: 10020
//! notes: Harvested from the #10020 review (rev-m33; written fresh from 14.2). The copy form of
//!   l4_4_1910: Sorted() carries the same `where T: IComparable<T>` as Sort() (stdlib 4.4), so the two
//!   forms admit the same element types. The receiver keeps its order and the copy is sorted, so the
//!   program prints the receiver first and the copy second.
module Conf;
// trace: the receiver a holds 3, 1, 2 and is not reordered by Sorted(); the copy s holds 1, 2, 3 (ascending A)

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
    using var s := a.Sorted();
    Console.WriteLine(a[0].A.ToString() + " " + a[1].A.ToString() + " " + a[2].A.ToString());
    Console.WriteLine(s[0].A.ToString() + " " + s[1].A.ToString() + " " + s[2].A.ToString());
  end Main;
end Program;
