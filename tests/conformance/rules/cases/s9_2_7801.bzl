//! case: s9_2_7801
//! doc: spec
//! section: 9.2
//! title: a skipped auto-property is printed and a skipped explicit field is not
//! rule: An explicit field has neither, and the clause does not add them: the generated
//!   `ToString` never prints an explicit field.
//! cites: 9.2, 8.5
//! expect: run
//! output: Entry(Lo: 1, Tag: 9)
//! issue: 11381
module Conf;

public record Entry
  private equality skip _n: int;
  public readonly property Lo: int;
  public readonly property Tag: int equality skip;

  public constructor(lo: int)
    _n := 4;
    Lo := lo;
    Tag := 9;
  end constructor;
end Entry;

public class Program
  public static method Main()
    Console.WriteLine($"{new Entry(1)}");
  end Main;
end Program;
