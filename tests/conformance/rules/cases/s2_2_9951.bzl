//! case: s2_2_9951
//! doc: spec
//! section: 2.2
//! title: a user generic DayOfWeek<T> does not suppress the always-available DayOfWeek
//! rule: a non-generic `Counter` and the always-available `Counter<K>` are two names,
//!   neither colliding with nor shadowing the other
//! cites: 2.2, 2.8.3, 2.3
//! expect: run
//! output: 0
//!   5
module Conf;

public class DayOfWeek<T>
  public constructor() end constructor;
end DayOfWeek;

public class Program
  public static method Main()
    // The BARE name reaches the always-available `DayOfWeek` (stdlib §2.5's
    // enum: Sunday = 0, Friday = 5), not the user's `DayOfWeek<T>` — the two
    // are two names, the arity being part of a type's identity (§2.8.3 rule 3).
    var w: DayOfWeek := DayOfWeek.Sunday;
    Console.WriteLine(int(w));
    var f: DayOfWeek := DayOfWeek.Friday;
    Console.WriteLine(int(f));
  end Main;
end Program;
