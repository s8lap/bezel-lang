//! case: s14_2_9902
//! doc: spec
//! section: 14.2
//! title: a base-clause bound is satisfied by W's extending-interface bound declared later
//! rule: a type-bound constraint naming I or an interface extending I, or a class bound naming a
//!   class that conforms to I under rule 1, directly or through a `where T: U` chain.
//! cites: 14.2, 14.1
//! expect: accept
//! issue: 10126
//! notes: Harvested from rev-m79b (#10126) (h14). 
module Conf;
// trace: IB<T> needs T: IFoo. W: IExt and IExt extends IFoo, so W's type-bound constraint names an interface extending IFoo (rule 6). IExt is declared after Box; IB declares no members so Box owes none.

interface IFoo
  method F();
end IFoo;

interface IB<T> where T: IFoo
end IB;

class Box<W>: IB<W> where W: IExt
end Box;

interface IExt: IFoo
  method G();
end IExt;
