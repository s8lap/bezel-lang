//! case: l5_9982
//! doc: stdlib
//! section: 5
//! title: Max with an identity selector over an enum that declares no IComparable is rejected
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 10.5, 14.2
//! expect: reject
//! diagnostic: does not conform to `IComparable<Plain>`
//! notes: Harvested from the #9471 review (r43-rev-m211-9471, probe a_repro). Plain is an enum with no
//!   inheritance clause, so it has no ordering: an enum has no intrinsic ordering (10.5), and U = Plain
//!   does not satisfy U: IComparable<U>. The call is therefore a compile error. Accepting twin:
//!   l5_9985, the same call over an enum that declares IComparable and CompareTo.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public class Program
  public static method Main()
    var lv := new Array<Plain>();
    lv.Add(Plain.B);
    lv.Add(Plain.C);
    lv.Add(Plain.A);
    Console.WriteLine(lv.Max(lambda(x) => x) = Plain.C);
  end Main;
end Program;
