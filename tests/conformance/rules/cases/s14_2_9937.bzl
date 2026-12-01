//! case: s14_2_9937
//! doc: spec
//! section: 14.2
//! title: a parameter bounded by IEntity<string> does not guarantee IEntity<int> for Repo<int, B>
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every substitution
//!   they admit
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 9209
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe s10_concrete_K_wrong; written fresh from
//!   14.2 case 1)
module Conf;
// trace: Wrap<B> constrains B: IEntity<string>. The field Repo<int, B> needs B: IEntity<int>; the bound names a different instantiation, which does not guarantee it: rejected.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public class Wrap<B> where B: IEntity<string>
  private _r: Repo<int, B>?;
end Wrap;
