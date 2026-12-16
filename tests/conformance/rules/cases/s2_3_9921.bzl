//! case: s2_3_9921
//! doc: spec
//! section: 2.3
//! title: a user class DayOfWeek of the SAME arity still shadows the always-available
//!   DayOfWeek
//! rule: every other always-available name may be shadowed by local declarations
//!   under the normal name-resolution rules
//! cites: 2.3, 2.2
//! expect: run
//! output: mine
module Conf;

public class DayOfWeek
  public static method Name(): string return "mine"; end Name;
end DayOfWeek;

public class Program
  public static method Main()
    // The user's arity-0 `DayOfWeek` and the always-available arity-0
    // `DayOfWeek` are the SAME name, so the user's shadows the prelude's.
    Console.WriteLine(DayOfWeek.Name());
  end Main;
end Program;
