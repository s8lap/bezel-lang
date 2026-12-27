//! case: s41_1_7993
//! doc: spec
//! section: 41.1
//! title: a copy that ends in the same expression is admitted
//! rule: A copy that is itself an unbound temporary of the same full expression ends before the
//!   temporary that it was made from and is admitted, as in `Rows().ToArray().Count`.
//! cites: 41.1, 37.6
//! expect: run
//! output: 2
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    Console.WriteLine(Rows().ToArray().Count);
  end Main;
end Program;
