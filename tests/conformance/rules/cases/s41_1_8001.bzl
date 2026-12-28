//! case: s41_1_8001
//! doc: spec
//! section: 41.1
//! title: a copy of a fresh array of arrays may not be an owned argument
//! rule: A copy of a fresh temporary's element borrows is rejected wherever it lands
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  static method Keep(owned xs: Array<Array<int>>): int => xs.Count;

  public static method Main()
    Console.WriteLine(Keep(Rows().ToArray()));
  end Main;
end Program;
