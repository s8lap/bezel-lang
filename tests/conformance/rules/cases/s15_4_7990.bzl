//! case: s15_4_7990
//! doc: spec
//! section: 15.4
//! title: AddRange from a call that returns an array of arrays is rejected
//! rule: A fresh borrowing-family temporary that may own its elements as nodes of a literal is
//!   such an argument too, and so is a query that holds one
//! cites: 15.4, 41.1
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    using var ws := new Array<Array<int>>();
    ws.AddRange(Rows());
    Console.WriteLine(ws.Count);
  end Main;
end Program;
