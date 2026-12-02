//! case: s14_2_9964
//! doc: spec
//! section: 14.2
//! title: a type parameter bounded by a later-declared interface extending IFoo satisfies IB's constraint
//! rule: **T is a type parameter** whose constraints guarantee conformance to I
//! cites: 14.2
//! expect: accept
//! issue: 10126
//! notes: Harvested from the #10126 review (rev-m79, REJECT review). A spec-decided must-still-admit control.
module Conf;
// trace: W: IExt, and IExt extends IFoo, so rule 6 ('a type-bound constraint naming I or an interface extending I') guarantees W conforms to IFoo and IB<W>'s bound holds; the later position of IExt is irrelevant for module-level types.

public interface IFoo
  method F();
end IFoo;

public interface IB<T> where T: IFoo
end IB;

public class Box<W>: IB<W> where W: IExt
end Box;

public interface IExt: IFoo
  method G();
end IExt;
