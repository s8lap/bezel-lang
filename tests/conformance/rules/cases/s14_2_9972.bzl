//! case: s14_2_9972
//! doc: spec
//! section: 14.2
//! title: an inline array is not accepted at a built-in interface bound
//! rule: inline arrays declare no interface conformances (unlike records, which may implement interfaces), so the value does not satisfy the interface contract.
//! cites: 14.2, 15.1
//! expect: reject
//! diagnostic: constraint
//! issue: 10140
//! notes: Harvested from rev-m94 (r4). Admitting twin: s14_2_9975 (inline array at a value bound).
module Conf;
// trace: spec 15.1 says an inline array declares no interface conformances, so [2]int does not conform to IComparable<int> (rule 5 admits primitives only); Repo<[2]int> violates the bound at the field type, the single error.
public class Repo<T> where T: IComparable<int>
end Repo;

public class Use
  private _r: Repo<[2]int>?;
end Use;
