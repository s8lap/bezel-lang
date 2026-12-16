//! case: s2_7_9909
//! doc: spec
//! section: 2.7
//! title: a module named Guid still reaches the always-available Guid for its bare
//!   name
//! rule: every other always-available name may be shadowed by local declarations
//!   under the normal name-resolution rules, and stands in those rules where an
//!   imported bare name does
//! cites: 2.7, 2.3
//! expect: run
//! stdout: guid-ok
//! issue: 10720
//! notes: Must-still-admit control for the #10720 own-module flip, with a record type
//!   (Guid is an always-available System record, §2.3).
module Guid;
public class Program
  public static method Main(): int
    var g := Guid.NewGuid();
    Console.WriteLine("guid-ok");
    return 0;
  end Main;
end Program;
