//! case: s14_2_9930
//! doc: spec
//! section: 14.2
//! title: a class listing an interface that extends IEntity<K> satisfies where T: IEntity<K>
//! rule: that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2, 14.1
//! expect: run
//! output: 7
//! issue: 9208
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe a01_ext; written fresh from 14.2
//!   Interface conformance rule 1)
module Conf;
// trace: Z lists IFoo<int>, and IFoo<K> extends IEntity<K>, so Z conforms to IEntity<int>. Repo<int, Z> satisfies where T: IEntity<K> with K = int. Show returns z.Id = 7.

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

public class Program
  public static method Main()
    using var z := new Z(7);
    using var r := new Repo<int, Z>();
    Console.WriteLine(r.Show(z));
  end Main;
end Program;
