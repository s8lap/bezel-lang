//! case: s14_2_9974
//! doc: spec
//! section: 14.2
//! title: a function type is accepted at a class bound
//! rule: Non-nullable reference types only — classes (including `Array<T>`, `OwningArray<T>`, and other heap collection types), interfaces, `string`, function types.
//! cites: 14.2
//! expect: accept
//! issue: 10140
//! notes: Harvested from rev-m94 (m01). Rejecting twin: s14_2_9971.
module Conf;
// trace: `where T: class` lists function types among the admitted non-nullable reference types, so Repo<(int) -> int> is admitted.
public class Repo<T> where T: class
end Repo;

public class Use
  private _r: Repo<(int) -> int>?;
end Use;
