//! case: s14_2_9933
//! doc: spec
//! section: 14.2
//! title: an inherited interface of the wrong instantiation does not satisfy where T: IEntity<K>
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule
//!   above.
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 9208
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe r01_wrongK; written fresh from 14.2 (Z
//!   conforms to IEntity<int>, Repo<string, Z> asks IEntity<string>))
module Conf;
// trace: Z conforms to IEntity<int> only. new Repo<string, Z>() needs Z: IEntity<string>, which Z does not satisfy: error at that naming. With Repo<int, Z> the program is legal.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public interface IFoo<K>: IEntity<K>
end IFoo;

public class Z(id: int): IFoo<int>
  public readonly property Id: int := id;
end Z;

public class Use
  public static method Run()
    using var r := new Repo<string, Z>();
  end Run;
end Use;
