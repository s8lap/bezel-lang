//! case: s14_2_9980
//! doc: spec
//! section: 14.2
//! title: Base<W> in a base clause over an unconstrained W is refused at the naming, uninstantiated
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10046
//! notes: Harvested from the rev-m65 (#10046) review (probe r01_reject_base_clause_unconstrained)
module Conf;
// trace: Base<T> requires T: IFoo. The argument W is a type parameter of Box with no constraints, so its constraints guarantee nothing at the substitution W := int. 14.2 case 1 decides this at the naming Base<W>: refused, with no instantiation of Box needed.
public interface IFoo
  method F();
end IFoo;
public class Base<T> where T: IFoo
end Base;
public class Box<W> : Base<W>
end Box;
