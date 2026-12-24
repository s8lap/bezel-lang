//! case: s22_5_6301
//! doc: spec
//! section: 22.5
//! title: a named argument that names no parameter of Console.WriteLine is refused
//! rule: Each supplied argument binds **exactly one** parameter and each parameter is bound by **at most one** supplied argument
//! cites: 22.5, 22.6
//! expect: reject
//! diagnostic: has no parameter named
//! notes: Derived from the #6882 fix's refused shape: the built-in
//!   `Console.WriteLine` declares no parameter named `foo`, so the
//!   supplied argument binds no parameter and the call is refused where
//!   it names the parameter.

module Conf;
public class Program
  public static method Main()
    Console.WriteLine(foo := "x");
  end Main;
end Program;
