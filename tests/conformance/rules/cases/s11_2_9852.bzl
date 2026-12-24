//! case: s11_2_9852
//! doc: spec
//! section: 11.2
//! title: an abstract class that leaves out a static member of an interface it lists is rejected
//! rule: A static interface member (§11.8) has no `abstract` form in a class, so the class
//!   declares it with a body or inherits one that matches.
//! cites: 11.2, 11.8, 12.5
//! expect: reject
//! diagnostic: `Zero`
//! issue: 11330
module Conf;

public interface IUnit
  static method Zero(): int;
  method Id(): int;
end IUnit;

public class Uses
  public static method Get<T>(x: T): int where T: IUnit => T.Zero() + x.Id();
end Uses;

public abstract class Base: IUnit
  public abstract method Id(): int;
end Base;
