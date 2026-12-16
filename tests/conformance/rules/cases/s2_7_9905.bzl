//! case: s2_7_9905
//! doc: spec
//! section: 2.7
//! title: the module's own name File qualifies its own declaration when File is not
//!   imported
//! rule: Otherwise, match the longest dotted prefix of the chain against an imported
//!   module's full name (or the current module's). The remainder then resolves
//!   against that module's public declarations, continuing as in rule 1.
//! cites: 2.7, 2.3
//! expect: run
//! stdout: 42
//! issue: 10720
//! notes: The #10720 shape with the module named File (stdlib System.IO, not auto-
//!   imported, spec §2.3 row list). Sibling of s2_7_9904 (module Path).
module File;
public class Nope
  public static method A(): int => 42;
end Nope;
public class Program
  public static method Main(): int
    Console.WriteLine(File.Nope.A());
    return 0;
  end Main;
end Program;
