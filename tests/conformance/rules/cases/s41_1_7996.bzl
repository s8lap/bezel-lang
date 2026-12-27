//! case: s41_1_7996
//! doc: spec
//! section: 41.1
//! title: the entries of a fresh dictionary of arrays may not be kept
//! rule: the element, key or value type, nullable or not, is an interface or a trivial-dispose
//!   class (§37.8), `Object` included
//! cites: 41.1, 9.7
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Index(): owned Dictionary<string, Array<int>> => ["a": [1, 2]];

  public static method Main()
    using var a := Index().ToArray();
    Console.WriteLine(a[0].Value.Count);
  end Main;
end Program;
