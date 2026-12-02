//! case: s14_2_9900
//! doc: spec
//! section: 14.2
//! title: a base-clause bound over W is satisfied by W's class bound declared later
//! rule: a type-bound constraint naming I or an interface extending I, or a class bound naming a
//!   class that conforms to I under rule 1, directly or through a `where T: U` chain.
//! cites: 14.2, 14.1
//! expect: accept
//! issue: 10126
//! notes: Harvested from rev-m79b (#10126) (h14). Twin: the non-conforming-bound reject case.
module Conf;
// trace: Base<T> needs T: IFoo. In Box<W> the argument W is a type parameter, decided by W's own constraints: W: Mid, and Mid is a class listing IFoo (rule 1), so the class bound guarantees IFoo (rule 6). Mid is declared after Box, which is legal at module level. Twin: the reject below differs only in the bound (a class that does not conform).

interface IFoo
  method F();
end IFoo;

class Base<T> where T: IFoo
end Base;

class Box<W>: Base<W> where W: Mid
end Box;

class Mid: IFoo
  public method F()
  end F;
end Mid;
