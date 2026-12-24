//! case: s14_2_9963
//! doc: spec
//! section: 14.2
//! title: a type parameter bounded by a later-declared class implementing IFoo satisfies Base's constraint
//! rule: **T is a type parameter** whose constraints guarantee conformance to I
//! cites: 14.2
//! expect: accept
//! issue: 10126
//! notes: Harvested from the #10126 review (rev-m79, a REJECT review: the fix is not on staging). A spec-decided must-still-admit control. The REJECT shape (W: IBar) is not harvested here: the current compiler admits it, so it is a defect candidate for #10126.
module Conf;
// trace: W: Mid, and Mid implements IFoo (rule 1), so W's constraints guarantee conformance to IFoo (rule 6) and Base<W>'s bound T: IFoo holds. Declaration order of module-level types is not significant (21.10 makes only local types order-significant), so Mid's later position is irrelevant.

public interface IFoo
  method F();
end IFoo;

public class Base<T> where T: IFoo
end Base;

public class Box<W>: Base<W> where W: Mid
end Box;

public abstract class Mid: IFoo
  public abstract method F();
end Mid;
