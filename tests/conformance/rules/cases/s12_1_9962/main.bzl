//! case: s12_1_9962
//! doc: spec
//! section: 12.1
//! title: a class overrides both virtual overloads of an imported base
//! rule: To override a virtual member in a derived class, mark the matching member `override`.
//! cites: 12.1, 2.8.2
//! expect: run
//! output: 23
//!   24
//! issue: 6701
//! notes: Multi-module: lib.bzl declares the base overloads, main.bzl overrides them. Harvested
//!   from the rv-emitter-1 review (probes L2 and M4).
module App;
import Lib;

public class D: B
  public constructor()
  end constructor;
  public override method R(a: int): int => 23;
  public override method R(a: string): int => 24;
end D;

public class Program
  public static method Main()
    var b: B := new D();
    Console.WriteLine(b.R(1));
    Console.WriteLine(b.R("x"));
  end Main;
end Program;
