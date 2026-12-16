//! case: s2_7_9908
//! doc: spec
//! section: 2.7
//! title: a module named Console still reaches the always-available Console for its
//!   bare name
//! rule: every other always-available name may be shadowed by local declarations
//!   under the normal name-resolution rules, and stands in those rules where an
//!   imported bare name does
//! cites: 2.7, 2.3
//! expect: run
//! stdout: console-still-works
//! issue: 10720
//! notes: Must-still-admit control for the #10720 own-module flip: Console is an
//!   always-available name (§2.3 auto-imported System row), found by rule 1 as a
//!   bare name, so the own module name does not capture it.
module Console;
public class Program
  public static method Main(): int
    Console.WriteLine("console-still-works");
    return 0;
  end Main;
end Program;
