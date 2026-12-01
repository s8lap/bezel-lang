//! case: s14_2_9931
//! doc: spec
//! section: 14.2
//! title: an extending interface with swapped parameters passes the matching K to the inherited IEntity
//! rule: that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2, 14.1
//! expect: run
//! output: 4
//! issue: 9208
//! notes: Harvested from the rev-m37 (#9208, #9209) review (probe a04_swapped_params; written fresh from
//!   14.2 Interface conformance rule 1)
module Conf;
// trace: Z lists IPair<string, int>; IPair<A, B> extends IEntity<B>, so Z conforms to IEntity<int> (B = int). Repo<int, Z> is satisfied. Show returns z.Id = 4.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;

public class Repo<K, T> where T: IEntity<K>
  public method Show(t: T): K => t.Id;
end Repo;

public interface IPair<A, B>: IEntity<B>
end IPair;

public class Z(id: int): IPair<string, int>
  public readonly property Id: int := id;
end Z;

public class Program
  public static method Main()
    using var z := new Z(4);
    using var r := new Repo<int, Z>();
    Console.WriteLine(r.Show(z));
  end Main;
end Program;
