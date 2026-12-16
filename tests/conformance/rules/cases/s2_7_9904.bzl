//! case: s2_7_9904
//! doc: spec
//! section: 2.7
//! title: the module's own name Path qualifies its own declaration when Path is not
//!   imported
//! rule: Otherwise, match the longest dotted prefix of the chain against an imported
//!   module's full name (or the current module's). The remainder then resolves
//!   against that module's public declarations, continuing as in rule 1.
//! cites: 2.7, 2.3
//! expect: run
//! stdout: 42
//! issue: 10720
module Path;
public class Nope
  public static method A(): int => 42;
end Nope;
public class Program
  public static method Main(): int
    Console.WriteLine(Path.Nope.A());
    return 0;
  end Main;
end Program;
