//! case: s15_4_7997
//! doc: spec
//! section: 15.4
//! title: AddRange from a sorted copy of a named array of arrays is admitted
//! rule: What a bulk copy takes from any other fresh borrowing-family temporary is sourced
//!   where its elements came from, and the store rule judges those sources.
//! cites: 15.4, 41.1
//! expect: run
//! output: 1
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    using var rows := Rows();
    using var ws := new Array<Array<int>>();
    ws.AddRange(rows.Sorted(lambda(l, r) => l.Count - r.Count));
    Console.WriteLine(ws[0].Count);
  end Main;
end Program;
