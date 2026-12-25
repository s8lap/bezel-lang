//! case: s11_2_6405
//! doc: spec
//! section: 11.2
//! title: a class inherits the static member of an interface it lists from its base class
//! rule: A static interface member (§11.8) has no `abstract` form in a class, so the class
//!   declares it with a body or inherits one that matches.
//! cites: 11.2, 11.8, 14.2
//! expect: run
//! output: 42
//! issue: 11330
//! notes: Harvested from the rv-11330 review's harvest list, program rD02: the
//!   interface IUnit declares the static method Zero, the base class Root
//!   declares it with a body, and the class Impl lists the interface and the
//!   base without declaring anything of its own. The static interface member
//!   has no `abstract` form in a class, so the class declares it with a body
//!   or inherits one that matches: the inherited public static Zero matches
//!   the interface's member, and the call through the type parameter reaches
//!   it, so the program prints 42.
module Conf;

public interface IUnit
  static method Zero(): int;
end IUnit;

public class Uses
  public static method Get<T>(x: T): int where T: IUnit => T.Zero();
end Uses;

public class Root
  public static method Zero(): int => 42;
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
