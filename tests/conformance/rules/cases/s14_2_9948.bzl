//! case: s14_2_9948
//! doc: spec
//! section: 14.2
//! title: a user generic class listing the bound interface satisfies it at any instantiation
//! rule: **T is a class** that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2, 14.1
//! expect: run
//! output: ok
//! issue: 10069
//! notes: Harvested by R44 h09 from the m59d review probe; verdict traced from the cited sentence.
module Conf;
// trace: Box<string> is a class that lists IEntity<int> in its inheritance clause (rule 1, independent of its own type argument), so Repo<int, Box<string>> is well-formed. Main prints ok.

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
  private _r: Repo<int, Box<string>>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
