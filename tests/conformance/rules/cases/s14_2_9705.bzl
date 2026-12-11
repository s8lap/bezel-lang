//! case: s14_2_9705
//! doc: spec
//! section: 14.2
//! title: Object is refused at an IEquatable bound as at an IComparable one
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following
//!   holds: ... `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per
//!   the rule above.
//! cites: 14.2, 8.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from rev-m115 (s14_2_cand_10472_c; #10472, fixed on r30-c1 by 6c0c68ef3, issue still
//!   open until the push). 
module Conf;
// trace: Same as s14_2_9703 with I = IEquatable<T>: Object conforms to no interface, so `C<Object>` fails `where T: IEquatable<T>`.
public class C<T> where T: IEquatable<T>
end C;
public class Program
  public static method Main(): int
    var c: C<Object>? := null;
    return 0;
  end Main;
end Program;
