//! case: s14_2_9970
//! doc: spec
//! section: 14.2
//! title: the unit type is not accepted at a user-interface bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 10139
//! notes: Harvested from rev-m94 (r1). Admitting twin: s14_2_9973 (unit at a value bound).
module Conf;
// trace: IFoo is a user interface; the unit type `()` is not a class, record, interface, enum, primitive, type parameter or choice, so none of conformance rules 1-7 makes it conform to IFoo; Repo<()> violates `where T: IFoo` at the field type, the single error.
public interface IFoo
end IFoo;

public class Repo<T> where T: IFoo
end Repo;

public class Use
  private _r: Repo<()>?;
end Use;
