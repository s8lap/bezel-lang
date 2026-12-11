//! case: s14_2_9601
//! doc: spec
//! section: 14.2
//! title: a primitive int does not satisfy a direct bound INumber<long>
//! rule: a witness is matched by its exact substituted signature ... `where T: IFoo` admits
//!   exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 11.8, stdlib 2.19
//! expect: reject
//! diagnostic: constraint
//! notes: Harvested from rev-m98 (#10564, 10564_reject_direct_bound_*). The bound names
//!   INumber<long> (well-formed, long conforms to INumber<long>) instead of the candidate's
//!   INumber<TimeSpan>, so the bound clause has no second error ground.
module Conf;
// trace: F<int> instantiates T := int against where T: INumber<long>. int conforms to INumber<int>
//   only; its intrinsic + has the signature (int, int) -> int, not the exact substituted (long,
//   long) -> long that INumber<long> requires, so int does not conform and the call F<int>(1)
//   is rejected at the instantiation. The line F<long>(1L) (long conforms to INumber<long>) is
//   the in-file accepting twin and is admitted; the single error site is the F<int> call.
public static class H
  public static method F<T>(a: T): int where T: INumber<long>
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<long>(1L));
    Console.WriteLine(H.F<int>(1));
  end Main;
end Program;
