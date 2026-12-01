//! case: s14_2_9934
//! doc: spec
//! section: 14.2
//! title: an open naming Repo<B, A> over Wrap<A, B> where B: IEntity<A> is refused though Wrap is never used
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every substitution
//!   they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 9209
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe s01_swapped_uninst, twin s02; written
//!   fresh from 14.2 case 1 (Wrap constrains B, not A, so A is not guaranteed IEntity<B>))
module Conf;
// trace: Wrap<A, B> constrains only B: IEntity<A>. The field Repo<B, A> needs A: IEntity<B>; A is unconstrained, so its constraints guarantee nothing: rejected at that site.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public class Wrap<A, B> where B: IEntity<A>
  private _r: Repo<B, A>?;
end Wrap;
