//! case: s14_2_9903
//! doc: spec
//! section: 14.2
//! title: a two-level class chain declared after the use guarantees the base-clause bound
//! rule: a type-bound constraint naming I or an interface extending I, or a class bound naming a
//!   class that conforms to I under rule 1, directly or through a `where T: U` chain.
//! cites: 14.2, 14.1
//! expect: accept
//! issue: 10126
//! notes: Harvested from rev-m79b (#10126) (h14). 
module Conf;
// trace: W: Mid2, Mid2 inherits from Mid, Mid lists IFoo: Mid2 conforms to IFoo by inheriting from a class that conforms (rule 1), so W's class bound names a class conforming under rule 1 (rule 6). Both Mid2 and Mid are declared after Box.

interface IFoo
  method F();
end IFoo;

class Base<T> where T: IFoo
end Base;

class Box<W>: Base<W> where W: Mid2
end Box;

class Mid2: Mid
end Mid2;

class Mid: IFoo
  public method F()
  end F;
end Mid;
