//! case: s14_2_9971
//! doc: spec
//! section: 14.2
//! title: a function type is not accepted at a built-in interface bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 27.7.1
//! expect: reject
//! diagnostic: constraint
//! issue: 10140
//! notes: Harvested from rev-m94 (r3). Admitting twin: s14_2_9974 (function type at a class bound).
module Conf;
// trace: IComparable<int> is conformed to by int (rule 5) and by types listing it; a function type is none of the seven candidate kinds, so Repo<(int) -> int> violates `where T: IComparable<int>` at the field type, the single error.
public class Repo<T> where T: IComparable<int>
end Repo;

public class Use
  private _r: Repo<(int) -> int>?;
end Use;
