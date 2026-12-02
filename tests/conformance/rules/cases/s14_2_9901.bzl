//! case: s14_2_9901
//! doc: spec
//! section: 14.2
//! title: a base-clause generic-interface bound is satisfied by W's interface bound declared later
//! rule: a type-bound constraint naming I or an interface extending I, or a class bound naming a
//!   class that conforms to I under rule 1, directly or through a `where T: U` chain.
//! cites: 14.2, 14.1
//! expect: accept
//! issue: 10126
//! notes: Harvested from rev-m79b (#10126) (h14). 
module Conf;
// trace: Base<T> needs T: IFoo<int>. W: IMid and IMid extends IFoo<int> (interface extension chain), so W's type bound names an interface extending IFoo<int> (rule 6). IMid is declared after Box.

interface IFoo<T>
  method F();
end IFoo;

class Base<T> where T: IFoo<int>
end Base;

class Box<W>: Base<W> where W: IMid
end Box;

interface IMid: IFoo<int>
end IMid;
