//! case: s41_1_8004
//! doc: spec
//! section: 41.1
//! title: the values of a fresh dictionary of arrays may not be kept
//! rule: what is read from an unbound borrowing-family temporary, directly, through a span or a
//!   `Keys` or `Values` view over it, or through one of its elements, is sourced at the
//!   temporary where both of these hold
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Index(): owned Dictionary<string, Array<int>> => ["a": [1, 2]];

  public static method Main()
    using var a := Index().Values.ToArray();
    Console.WriteLine(a[0].Count);
  end Main;
end Program;
