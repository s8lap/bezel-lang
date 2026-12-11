//! case: s14_2_9604
//! doc: spec
//! section: 14.2
//! title: a class bound T: INumber<U> rejects Pair<int, long>
//! rule: a witness is matched by its exact substituted signature ... `where T: IFoo` admits
//!   exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, stdlib 2.19
//! expect: reject
//! diagnostic: constraint
//! notes: Harvested from rev-m98 (#10564, 10564_reject_class_dependent_bound). The candidate's U
//!   := TimeSpan is replaced by long with U constrained by INumber<U>, so the declaration has
//!   no second error ground.
module Conf;
// trace: Pair<int, long> substitutes T := int, U := long; the bound where T: INumber<U> is
//   INumber<long>, which int does not satisfy (int conforms at INumber<int> only), so the
//   instantiation naming the type is rejected. Pair<int, int> would be admitted.
public class Pair<T, U> where T: INumber<U> where U: INumber<U>
  public method Z(): int
    return 1;
  end Z;
end Pair;
public class Program
  public static method Main()
    var q := new Pair<int, long>();
    Console.WriteLine(q.Z());
  end Main;
end Program;
