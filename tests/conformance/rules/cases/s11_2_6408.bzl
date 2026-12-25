//! case: s11_2_6408
//! doc: spec
//! section: 11.2
//! title: a base class's static member of another signature does not implement an interface's member
//! rule: A member matches an interface member when it is declared `public`, has the same
//!   name, the same arity (parameter count) …
//! cites: 11.2, 11.8, 22.6
//! expect: reject
//! diagnostic: does not implement static interface member
//! issue: 11330
//! notes: Harvested from the rv-11330 review's harvest list, program rD09: the
//!   interface IUnit declares the static method Zero() and the base class Root
//!   declares Zero(x: int) instead. A class implements an interface implicitly
//!   by declaring matching public members, and the base's member takes an
//!   argument where the interface's takes none, so it does not match and the
//!   class lists the interface with no matching public member and is refused.
//!   The accepting twin s11_2_6405 is the same program with the base's member
//!   taking no argument.
module Conf;

public interface IUnit
  static method Zero(): int;
end IUnit;

public class Uses
  public static method Get<T>(x: T): int where T: IUnit => T.Zero();
end Uses;

public class Root
  public static method Zero(x: int): int => 42;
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
