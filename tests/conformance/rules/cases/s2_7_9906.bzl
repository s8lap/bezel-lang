//! case: s2_7_9906
//! doc: spec
//! section: 2.7
//! title: the current module's own name qualifies its own declaration when the name is
//!   not a stdlib type
//! rule: Otherwise, match the longest dotted prefix of the chain against an imported
//!   module's full name (or the current module's). The remainder then resolves
//!   against that module's public declarations, continuing as in rule 1.
//! cites: 2.7
//! expect: run
//! stdout: 42
module OwnX;
public class Nope
  public static method A(): int => 42;
end Nope;
public class Program
  public static method Main(): int
    Console.WriteLine(OwnX.Nope.A());
    return 0;
  end Main;
end Program;
