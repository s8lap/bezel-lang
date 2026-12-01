//! case: s14_2_9936
//! doc: spec
//! section: 14.2
//! title: an open naming Repo<A, B> over an unconstrained B is refused
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every substitution
//!   they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 9209
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe s07_nobound; written fresh from 14.2
//!   case 1)
module Conf;
// trace: Wrap<A, B> declares no constraint on B. The field Repo<A, B> needs B: IEntity<A>, which an unconstrained B does not guarantee (it admits int): rejected.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public class Wrap<A, B>
  private _r: Repo<A, B>?;
end Wrap;
