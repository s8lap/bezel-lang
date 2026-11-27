//! case: l5_9984
//! doc: stdlib
//! section: 5
//! title: Max with an identity selector over the keys of a Dictionary of a plain enum is rejected
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 10.5, 14.2
//! expect: reject
//! diagnostic: does not conform to `IComparable<Plain>`
//! notes: Harvested from the #9471 review (r43-rev-m211-9471, probe a_dict_keys). The keys of a
//!   Dictionary<Plain, int> are a sequence of Plain, so the identity selector yields Plain, which does
//!   not conform to IComparable<Plain>; an enum has no intrinsic ordering (10.5). The source collection
//!   kind changes nothing about the constraint.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public class Program
  public static method Main()
    var d := new Dictionary<Plain, int>();
    d.Add(Plain.B, 1);
    Console.WriteLine(d.Keys.Max(lambda(x) => x) = Plain.B);
  end Main;
end Program;
