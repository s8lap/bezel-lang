//! case: s14_2_9905
//! doc: spec
//! section: 14.2
//! title: a base-clause bound over a non-conforming class bound is rejected (declared earlier)
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: IFoo
//! issue: 10126
//! notes: Harvested from rev-m79b (#10126) (h14). 
module Conf;
// trace: Same as the forward-order reject with Other declared before Box: Other conforms to no IFoo, W's bound does not guarantee it, Base<W> is rejected. Order must not change the verdict.

interface IFoo
  method F();
end IFoo;

class Base<T> where T: IFoo
end Base;

class Other
end Other;

class Box<W>: Base<W> where W: Other
end Box;
