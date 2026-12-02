//! case: s14_2_9973
//! doc: spec
//! section: 14.2
//! title: the unit type is accepted at a value bound
//! rule: primitives, inline arrays (all forms, including `[N owned]…` owning forms), and the unit type.
//! cites: 14.2
//! expect: accept
//! issue: 10139
//! notes: Harvested from rev-m94 (m03). Rejecting twin: s14_2_9970.
module Conf;
// trace: `where T: value` admits the unit type by the quoted sentence, so Repo<()> is admitted at the field type; no interface bound is involved.
public class Repo<T> where T: value
end Repo;

public class Use
  private _r: Repo<()>?;
end Use;
