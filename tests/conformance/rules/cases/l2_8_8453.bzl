//! case: l2_8_8453
//! doc: stdlib
//! section: 2.8
//! title: an int method type argument at a bound that names the class's TimeSpan argument is refused
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: reject
//! diagnostic: type argument
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. The accepting counterpart is the admit_class_bounds_own_type case (own-type bounds).
module Conf;
// trace: b is Box<TimeSpan>, so Foo<S> where S: IComparable<T> is IComparable<TimeSpan>. S = int conforms to IComparable<int> only, and the interface is invariant, so int does not satisfy IComparable<TimeSpan>: refused at the type argument.
public class Box<T>
  public method Foo<S>(a: S): int where S: IComparable<T>
    return 7;
  end Foo;
end Box;
public class Program
  public static method Main()
    var b := new Box<TimeSpan>();
    Console.WriteLine(b.Foo<int>(1));
  end Main;
end Program;
