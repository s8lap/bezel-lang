//! case: l2_8_8456
//! doc: stdlib
//! section: 2.8
//! title: naming a class at an int type argument whose bound is IComparable<TimeSpan> is refused
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: reject
//! diagnostic: type argument
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews.
module Conf;
// trace: Repo<T> where T: IComparable<TimeSpan>; new Repo<int>() names T = int. int conforms to IComparable<int> only and the interface is invariant, so the naming site is refused.
public class Repo<T> where T: IComparable<TimeSpan>
end Repo;
public class Program
  public static method Main()
    var r := new Repo<int>();
    Console.WriteLine("ok");
  end Main;
end Program;
