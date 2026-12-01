//! case: s14_2_9938
//! doc: spec
//! section: 14.2
//! title: a where B: U chain whose U is bounded by IEntity<A> guarantees the bound for Repo<A, B>
//! rule: a type-bound constraint naming I or an interface extending I, or a class bound naming a class
//!   that conforms to I under rule 1, directly or through a `where T: U` chain
//! cites: 14.2
//! expect: accept
//! issue: 9209
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe s05b_chain; written fresh from 14.2
//!   Interface conformance rule 6)
module Conf;
// trace: Wrap<A, B, U> declares B: U and U: IEntity<A>. B's constraints guarantee IEntity<A> through the where T: U chain (rule 6), so Repo<A, B> is satisfied: admitted.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public class Wrap<A, B, U> where B: U where U: IEntity<A>
  private _r: Repo<A, B>?;
end Wrap;
