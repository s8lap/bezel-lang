//! case: s41_1_7992
//! doc: spec
//! section: 41.1
//! title: a fresh array of arrays may be sorted in place and returned
//! rule: a declared return type does not say whether a literal built the collection that a call
//!   returns
//! cites: 41.1, 15.4
//! expect: run
//! output: 1
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  static method Kept(): owned Array<Array<int>>
    var rows := Rows();
    rows.Sort(lambda(l, r) => l.Count - r.Count);
    return rows;
  end Kept;

  public static method Main()
    using var a := Kept();
    Console.WriteLine(a[0].Count);
  end Main;
end Program;
