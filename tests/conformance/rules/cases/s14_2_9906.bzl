//! case: s14_2_9906
//! doc: spec
//! section: 14.2
//! title: a user class listing a user generic bound is admitted at the bound
//! rule: that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2
//! expect: accept
//! issue: 10104
//! notes: Harvested from rev-m88 (#10104) (h14). 
module Conf;
// trace: Impl lists IEntity<int> and declares the matching public property, so Impl conforms to IEntity<int> by rule 1; Repo<int, Impl> satisfies T: IEntity<K> at K := int. Must stay admitted after a fix that rejects non-conforming user-bound arguments.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
end Repo;

public class Impl: IEntity<int>
  public readonly property Id: int := 0;
end Impl;

public class Use
  private _r: Repo<int, Impl>?;
end Use;
