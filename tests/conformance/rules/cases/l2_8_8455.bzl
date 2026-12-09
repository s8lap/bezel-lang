//! case: l2_8_8455
//! doc: stdlib
//! section: 2.8
//! title: an inferred decimal type argument at a method bound IComparable<DateTime> is refused
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: reject
//! diagnostic: type argument
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews.
module Conf;
// trace: F<S> where S: IComparable<DateTime>; H.F(default(decimal)) infers S = decimal. decimal conforms to IComparable<decimal> only and the interface is invariant, so the inferred argument does not satisfy the bound: refused.
public static class H
  public static method F<S>(a: S): int where S: IComparable<DateTime>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F(default(decimal)));
  end Main;
end Program;
