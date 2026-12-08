//! case: s14_2_5805
//! doc: spec
//! section: 14.2
//! title: the stdlib record DateTime satisfies a method bound where T: IComparable<T>
//! rule: that lists I (or any interface extending I) in its inheritance clause and
//!   declares matching members
//! cites: 14.2
//! expect: run
//! output: 5
//! notes: stdlib 2.5 declares `public record DateTime: IComparable<DateTime>, ...`, so
//!   rule 2 holds at the written <DateTime> against the bound
//!   IComparable<T> with T = DateTime.
module Conf;
public class Helpers
  public static method Tag<T>(): int where T: IComparable<T>
    return 5;
  end Tag;
end Helpers;
public class Program
  public static method Main(): int
    Console.WriteLine(Helpers.Tag<DateTime>());
    return 0;
  end Main;
end Program;
