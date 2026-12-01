//! case: l4_4_1915
//! doc: stdlib
//! section: 4.4
//! title: Array<C>.Sort() is rejected when C's generic base supplies IComparable<D>, not IComparable<C>
//! rule: public method Sort() where T: IComparable<T>;
//! cites: 4.4, 14.2, 14.1
//! expect: reject
//! diagnostic: IComparable
//! issue: 10020
//! notes: Harvested from the #10020 review (rev-m33, probe rev_m33_wrongarg_reject; written fresh from
//!   14.2). C: B<D> inherits from B<D>, which conforms to IComparable<D>: C conforms to
//!   IComparable<D> and not to IComparable<C> (IComparable is invariant, stdlib 2.8), so `T := C`
//!   fails Sort's constraint. Accepting twin: l4_4_1910 (the base's argument is the element class).
module Conf;
// trace: B<D> gives IComparable<D>; Array<C>.Sort() needs C: IComparable<C>; C's only IComparable is
// trace: IComparable<D>, a different instantiation, so the call is rejected at a.Sort()

public class B<T>: IComparable<T>
  public method CompareTo(other: T): int => 0;
end B;

public class D: B<D>
end D;

public class C: B<D>
end C;

public class Program
  public static method Main()
    using var c := new C();
    using var a := new Array<C>(1, c);
    a[0] := c;
    a.Sort();
  end Main;
end Program;
