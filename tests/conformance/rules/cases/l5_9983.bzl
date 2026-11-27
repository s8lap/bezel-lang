//! case: l5_9983
//! doc: stdlib
//! section: 5
//! title: Max with a record-field selector yielding an enum that declares no IComparable is rejected
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 10.5, 14.2
//! expect: reject
//! diagnostic: does not conform to `IComparable<Plain>`
//! notes: Harvested from the #9471 review (r43-rev-m211-9471, probe a_record_field_selector). The
//!   selector projects the enum-typed field P of a record, so U = Plain, which does not conform to
//!   IComparable<Plain>; an enum has no intrinsic ordering (10.5). Accepting twin: l5_9931 orders the
//!   same record shape by an enum that declares CompareTo.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public record R(P: Plain, N: int);

public class Program
  public static method Main()
    var rs := new Array<R>();
    rs.Add(new R(Plain.B, 1));
    Console.WriteLine(rs.Max(lambda(r) => r.P) = Plain.B);
  end Main;
end Program;
