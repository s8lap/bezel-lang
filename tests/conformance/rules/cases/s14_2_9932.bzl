//! case: s14_2_9932
//! doc: spec
//! section: 14.2
//! title: a class inheriting a generic base class that implements IEntity<Q> satisfies where T: IEntity<K>
//! rule: that inherits from a class which conforms to I
//! cites: 14.2, 14.1
//! expect: run
//! output: 5
//! issue: 9208
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe a06_generic_base_class; written fresh
//!   from 14.2 Interface conformance rule 1)
module Conf;
// trace: D inherits Base<int>, and Base<Q> implements IEntity<Q>, so D conforms to IEntity<int>. Repo<int, D> is satisfied. Show returns d.Id = 5.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public class Base<Q>(id: Q): IEntity<Q>
  public readonly property Id: Q := id;
end Base;

public class D(id: int): Base<int>(id)
end D;

public class Program
  public static method Main()
    using var d := new D(5);
    using var r := new Repo<int, D>();
    Console.WriteLine(r.Show(d));
  end Main;
end Program;
