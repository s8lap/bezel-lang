//! case: l4_4_1914
//! doc: stdlib
//! section: 4.4
//! title: Array<G<int>>.Sort() is admitted for a generic class G<T> that derives from B<G<T>>
//! rule: public method Sort() where T: IComparable<T>;
//! cites: 4.4, 14.2, 14.1
//! expect: run
//! output: 1 2 3
//! issue: 10020
//! notes: Harvested from the #10020 review (rev-m33, probe rev_m33_openderived_admit; written fresh from
//!   14.2). G<T>: B<G<T>> makes G<int>'s base B<G<int>>, which conforms to IComparable<G<int>>, so
//!   G<int> conforms to IComparable<G<int>> by rule 1 (inherited implementation).
module Conf;
// trace: ascending A as in l4_4_1910; the elements 3, 1, 2 print as "1 2 3"

public class B<T>: IComparable<T>
  public virtual method Cmp(other: T): int => 0;
  public method CompareTo(other: T): int => Cmp(other);
end B;

public class G<T>: B<G<T>>
  public A: int;
  public constructor(a: int)
    A := a;
  end constructor;
  public override method Cmp(other: G<T>): int => A - other.A;
end G;

public class Program
  public static method Main()
    using var g3 := new G<int>(3);
    using var g1 := new G<int>(1);
    using var g2 := new G<int>(2);
    using var a := new Array<G<int>>(3, g3);
    a[0] := g3;
    a[1] := g1;
    a[2] := g2;
    a.Sort();
    Console.WriteLine(a[0].A.ToString() + " " + a[1].A.ToString() + " " + a[2].A.ToString());
  end Main;
end Program;
