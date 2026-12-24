//! case: s11_2_9845
//! doc: spec
//! section: 11.2
//! title: one member overrides an abstract base member and implements an interface member
//! rule: On a class, a member that implements an interface member is marked `override` only
//!   where it also overrides a virtual member of a base class.
//! cites: 11.2, 12.1
//! expect: run
//! output: 2
//!   2
module Conf;

public interface ICount
  method Count(): int;
end ICount;

public abstract class Base
  public abstract method Count(): int;
end Base;

public class Two: Base, ICount
  public override method Count(): int => 2;
end Two;

public class Program
  public static method Main()
    using var t := new Two();
    var c: ICount := t;
    var b: Base := t;
    Console.WriteLine(c.Count());
    Console.WriteLine(b.Count());
  end Main;
end Program;
