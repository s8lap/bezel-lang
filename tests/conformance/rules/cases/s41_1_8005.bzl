//! case: s41_1_8005
//! doc: spec
//! section: 41.1
//! title: the keys of a fresh dictionary of arrays may be kept
//! rule: What a copy takes from any other borrowing-family temporary is sourced where its
//!   elements came from.
//! cites: 41.1, 15.4
//! expect: run
//! output: a
//! issue: 11624
module Conf;

public class Program
  static method Index(): owned Dictionary<string, Array<int>> => ["a": [1, 2]];

  public static method Main()
    using var a := Index().Keys.ToArray();
    Console.WriteLine(a[0]);
  end Main;
end Program;
