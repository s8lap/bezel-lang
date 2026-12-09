//! case: l2_8_8454
//! doc: stdlib
//! section: 2.8
//! title: an explicit int type argument at a method bound IComparable<TimeSpan> is refused
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: reject
//! diagnostic: type argument
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews.
module Conf;
// trace: F<S> where S: IComparable<TimeSpan>; F<int> names S = int. int conforms to IComparable<int> only and the interface is invariant, so the type argument does not satisfy the bound: refused.
public static class H
  public static method F<S>(a: S): int where S: IComparable<TimeSpan>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int>(default(int)));
  end Main;
end Program;
