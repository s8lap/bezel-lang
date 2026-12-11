//! case: s14_2_9602
//! doc: spec
//! section: 14.2
//! title: a dependent bound INumber<U> rejects int at U := long
//! rule: a witness is matched by its exact substituted signature ... `where T: IFoo` admits
//!   exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 11.8, 14.5, stdlib 2.19
//! expect: reject
//! diagnostic: constraint
//! notes: Harvested from rev-m98 (#10564, 10564_reject_dependent_bound_other_primitive). U is
//!   itself constrained by INumber<U> so the bound clause is well-formed; the accepting twin
//!   is the sibling run case with U := int.
module Conf;
// trace: F(1, 2L) infers T := int, U := long. where T: INumber<U> is then INumber<long>; int
//   conforms to INumber<int> only (exact substituted signature, the (long, long) witnesses do
//   not exist for int), so the substitution does not satisfy the bound and the call is
//   rejected. The accepting twin F(1, 2) (T := int, U := int) satisfies INumber<int>.
public static class H
  public static method F<T, U>(a: T, b: U): int where T: INumber<U> where U: INumber<U>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F(1, 2L));
  end Main;
end Program;
