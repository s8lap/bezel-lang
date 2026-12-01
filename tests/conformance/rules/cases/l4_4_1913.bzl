//! case: l4_4_1913
//! doc: stdlib
//! section: 4.4
//! title: Array<C>.Sort() is admitted when C reaches IComparable<C> through a two-level generic chain
//! rule: public method Sort() where T: IComparable<T>;
//! cites: 4.4, 14.2, 14.1
//! expect: run
//! output: 1 2 3
//! issue: 10020
//! notes: Harvested from the #10020 review (rev-m33, probe rev_m33_chain_admit; written fresh from
//!   14.2). C: M<C>, M<X>: B<X>, B<T>: IComparable<T>. Substituting at each base clause (14.1) gives
//!   M<C> a base B<C> that conforms to IComparable<C>; C inherits from M<C>, which inherits from a
//!   class that conforms, so 14.2 rule 1 applies transitively.
module Conf;
// trace: ascending A as in l4_4_1910; the elements 3, 1, 2 print as "1 2 3"

public class B<T>: IComparable<T>
  public virtual method Cmp(other: T): int => 0;
  public method CompareTo(other: T): int => Cmp(other);
end B;

public class M<X>: B<X>
end M;

public class C: M<C>
  public A: int;
  public constructor(a: int)
    A := a;
  end constructor;
  public override method Cmp(other: C): int => A - other.A;
end C;

public class Program
  public static method Main()
    using var c3 := new C(3);
    using var c1 := new C(1);
    using var c2 := new C(2);
    using var a := new Array<C>(3, c3);
    a[0] := c3;
    a[1] := c1;
    a[2] := c2;
    a.Sort();
    Console.WriteLine(a[0].A.ToString() + " " + a[1].A.ToString() + " " + a[2].A.ToString());
  end Main;
end Program;
