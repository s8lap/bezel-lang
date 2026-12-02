//! case: s14_2_9904
//! doc: spec
//! section: 14.2
//! title: a base-clause bound over a non-conforming class bound is rejected (declared later)
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: IFoo
//! issue: 10126
//! notes: Harvested from rev-m79b (#10126) (h14). 
module Conf;
// trace: Base<T> needs T: IFoo. W: Other, and Other lists no interface and has no base (rule 1 not met), so W's constraints do not guarantee IFoo and Base<W> is rejected at the base clause. Delete-test: removing the base clause leaves a legal file. Twin: the accept case differing only in the bound (Mid lists IFoo).

interface IFoo
  method F();
end IFoo;

class Base<T> where T: IFoo
end Base;

class Box<W>: Base<W> where W: Other
end Box;

class Other
end Other;
