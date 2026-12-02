//! case: s14_2_9975
//! doc: spec
//! section: 14.2
//! title: an inline array is accepted at a value bound
//! rule: primitives, inline arrays (all forms, including `[N owned]…` owning forms), and the unit type.
//! cites: 14.2, 15.1
//! expect: accept
//! issue: 10140
//! notes: Harvested from rev-m94 (m02). Rejecting twin: s14_2_9972.
module Conf;
// trace: `where T: value` admits inline arrays by the quoted sentence, so Repo<[2]int> is admitted at the field type.
public class Repo<T> where T: value
end Repo;

public class Use
  private _r: Repo<[2]int>?;
end Use;
