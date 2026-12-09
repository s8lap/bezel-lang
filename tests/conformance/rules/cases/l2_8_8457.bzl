//! case: l2_8_8457
//! doc: stdlib
//! section: 2.8
//! title: naming a class at an int type argument whose bound is IEquatable<DateTime> is refused
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: reject
//! diagnostic: type argument
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews.
module Conf;
// trace: Repo<T> where T: IEquatable<DateTime>; new Repo<int>() names T = int. int conforms to IEquatable<int> only and the interface is invariant, so the naming site is refused.
public class Repo<T> where T: IEquatable<DateTime>
end Repo;
public class Program
  public static method Main()
    var r := new Repo<int>();
    Console.WriteLine("ok");
  end Main;
end Program;
