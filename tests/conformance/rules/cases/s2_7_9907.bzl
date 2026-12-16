//! case: s2_7_9907
//! doc: spec
//! section: 2.7
//! title: the own-module qualifier is refused when the module declares no such member
//! rule: Otherwise, match the longest dotted prefix of the chain against an imported
//!   module's full name (or the current module's). The remainder then resolves
//!   against that module's public declarations, continuing as in rule 1.
//! cites: 2.7
//! expect: reject
//! diagnostic: Nope
//! issue: 10720
//! notes: The reject twin of s2_7_9904: in module Path the chain Path.Nope.A() matches
//!   the own module name as the prefix and the remainder Nope resolves against
//!   the module's public declarations; the module declares none, so it is an
//!   error at that segment. Admitting twin: s2_7_9904 (declares class Nope).
module Path;
public class Program
  public static method Main(): int
    Console.WriteLine(Path.Nope.A());
    return 0;
  end Main;
end Program;
