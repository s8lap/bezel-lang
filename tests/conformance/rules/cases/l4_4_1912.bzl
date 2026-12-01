//! case: l4_4_1912
//! doc: stdlib
//! section: 4.4
//! title: Array<Box>.Sort() orders a class that declares IComparable<Box> itself
//! rule: public method Sort() where T: IComparable<T>;
//! cites: 4.4, 14.2, 2.8
//! expect: run
//! output: 1
//!   2
//!   3
//! issue: 10020
//! notes: Harvested from the #10020 review (rev-m33; written fresh from 14.2). The direct-implementation
//!   control of l4_4_1910: 14.2 rule 1 admits a class that lists IComparable<Box> and declares the
//!   matching member itself. It must stay admitted next to the generic-base shape.
module Conf;
// trace: CompareTo(other) = A - other.A, ascending A; elements 3, 1, 2 sort to 1, 2, 3

public class Box: IComparable<Box>
  public A: int;
  public constructor(a: int)
    A := a;
  end constructor;
  public method CompareTo(other: Box): int => A - other.A;
end Box;

public class Program
  public static method Main()
    using var b3 := new Box(3);
    using var b1 := new Box(1);
    using var b2 := new Box(2);
    using var a := new Array<Box>(3, b3);
    a[0] := b3;
    a[1] := b1;
    a[2] := b2;
    a.Sort();
    Console.WriteLine(a[0].A.ToString());
    Console.WriteLine(a[1].A.ToString());
    Console.WriteLine(a[2].A.ToString());
  end Main;
end Program;
