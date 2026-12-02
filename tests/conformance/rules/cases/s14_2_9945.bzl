//! case: s14_2_9945
//! doc: spec
//! section: 14.2
//! title: a built-in LinkedList<int> as the type argument of a user interface bound is refused
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10069
//! notes: Harvested by R44 h09 from the m59a review probe; verdict traced from the cited sentence.
module Conf;
// trace: LinkedList<int> is a built-in class that lists no user interface, so rule 1 (a class that lists I) does not hold: it conforms to no IEntity<int>. Repo<int, LinkedList<int>> names an unsatisfied where T: IEntity<K> at the field type. Admitting twin (m59d) differs only by the argument: Ent.

public interface IEntity<K>
  readonly property Id: K;
end IEntity;
public class Repo<K, T> where T: IEntity<K>
end Repo;
public class Ent(id: int): IEntity<int>
  public readonly property Id: int := id;
end Ent;
public class Box<X>(id: int): IEntity<int>
  public readonly property Id: int := id;
end Box;

public class Use
  private _r: Repo<int, LinkedList<int>>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
