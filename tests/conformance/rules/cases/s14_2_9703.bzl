//! case: s14_2_9703
//! doc: spec
//! section: 14.2
//! title: Object is refused at a generic class's IComparable bound
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following
//!   holds: ... `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per
//!   the rule above.
//! cites: 14.2, 8.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from rev-m115 (s14_2_cand_10472_a; #10472, fixed on r30-c1 by 6c0c68ef3, issue still
//!   open until the push). 
module Conf;
// trace: `Object` is the root class: it lists no interface (rule 1) and is no record, interface, enum, primitive, type parameter or choice (rules 2-7), so it conforms to no interface and `where T: IComparable<T>` admits only the substitutions that conform: `C<Object>` fails the constraint at the type-argument list.
public class C<T> where T: IComparable<T>
end C;
public class Program
  public static method Main(): int
    var c: C<Object>? := null;
    return 0;
  end Main;
end Program;
