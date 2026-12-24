//! case: s11_2_9854
//! doc: spec
//! section: 11.2
//! title: an abstract class that lists IDisposable declares no Dispose
//! rule: A member that the compiler supplies, such as `Dispose()` (§37.1) or a synthesized
//!   `Serialize` (§9.8), needs no declaration.
//! cites: 11.2, 37.1
//! expect: run
//! output: 3
module Conf;

public abstract class Base: IDisposable
  public abstract method Id(): int;
end Base;

public class Leaf: Base
  public override method Id(): int => 3;
end Leaf;

public class Program
  public static method Main()
    using var l := new Leaf();
    Console.WriteLine(l.Id());
  end Main;
end Program;
