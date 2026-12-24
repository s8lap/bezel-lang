//! case: s11_2_9853
//! doc: spec
//! section: 11.2
//! title: an abstract class inherits the static member of an interface it lists
//! rule: so the class declares it with a body or inherits one that matches
//! cites: 11.2, 11.8, 14.2
//! expect: run
//! output: 42
//! issue: 11330
module Conf;

public interface IUnit
  static method Zero(): int;
  method Id(): int;
end IUnit;

public class Uses
  public static method Get<T>(x: T): int where T: IUnit => T.Zero() + x.Id();
end Uses;

public class Root
  public static method Zero(): int => 40;
end Root;

public abstract class Base: Root, IUnit
  public abstract method Id(): int;
end Base;

public class Leaf: Base
  public override method Id(): int => 2;
end Leaf;

public class Program
  public static method Main()
    using var l := new Leaf();
    Console.WriteLine(Uses.Get(l));
  end Main;
end Program;
