//! case: s11_2_6406
//! doc: spec
//! section: 11.2
//! title: a base class's private static member does not implement an interface's static member
//! rule: A member matches an interface member when it is declared `public`, has the same
//!   name, the same arity (parameter count) …
//! cites: 11.2, 11.8, 13.4
//! expect: reject
//! diagnostic: does not implement static interface member
//! issue: 11330
//! notes: Harvested from the rv-11330 review's harvest list, program rD07: the
//!   interface IUnit declares the static method Zero and the base class Root
//!   declares it private. A class implements an interface implicitly by
//!   declaring matching public members, and a private base member is not one
//!   the derived class inherits, so the class lists the interface with no
//!   matching public member and is refused. The accepting twin s11_2_6405 is
//!   the same program with the base's member public.
module Conf;

public interface IUnit
  static method Zero(): int;
end IUnit;

public class Uses
  public static method Get<T>(x: T): int where T: IUnit => T.Zero();
end Uses;

public class Root
  private static method Zero(): int => 42;
end Root;

public class Impl: Root, IUnit
end Impl;

public class Program
  public static method Main(): int
    using var i := new Impl();
    Console.WriteLine(Uses.Get(i).ToString());
    return 0;
  end Main;
end Program;
