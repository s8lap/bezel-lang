//! case: s14_2_9935
//! doc: spec
//! section: 14.2
//! title: an open naming Repo<A, B> over Wrap<A, B> where B: IEntity<A> is admitted by B's own bound
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every substitution
//!   they admit
//! cites: 14.2
//! expect: accept
//! issue: 9209
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe s02_unswapped_uninst; admitting twin of
//!   the previous case, written fresh from 14.2 case 1)
module Conf;
// trace: Wrap<A, B> constrains B: IEntity<A>. The field Repo<A, B> needs B: IEntity<A>, which B's own constraint guarantees: admitted.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public class Wrap<A, B> where B: IEntity<A>
  private _r: Repo<A, B>?;
end Wrap;
