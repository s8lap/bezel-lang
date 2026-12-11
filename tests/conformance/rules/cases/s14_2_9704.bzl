//! case: s14_2_9704
//! doc: spec
//! section: 14.2
//! title: Object is refused as the inferred type argument of a method bounded by IComparable
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following
//!   holds: ... `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per
//!   the rule above.
//! cites: 14.2, 8.1, 14.5
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from rev-m115 (s14_2_cand_10472_b; #10472, fixed on r30-c1 by 6c0c68ef3, issue still
//!   open until the push). 
module Conf;
// trace: `x` is an Object, so inference binds T := Object (§14.5). `Object` conforms to no interface (rule 1: it lists none; rules 2-7 do not apply), so `where T: IComparable<T>` is not satisfied: the call is rejected.
public class W
  public static method Id<T>(a: T): T where T: IComparable<T>
    return a;
  end Id;
end W;
public class Program
  public static method Main(): int
    var x: Object := 1;
    Console.WriteLine(W.Id(x));
    return 0;
  end Main;
end Program;
