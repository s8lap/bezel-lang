//! case: s41_1_7995
//! doc: spec
//! section: 41.1
//! title: a copy of a copy keeps the fresh array as its source
//! rule: The elements of a collection that one of these made keep the sources that they had
//!   where they were taken, a temporary that was copied from included.
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    using var a := Rows().ToArray().ToArray();
    Console.WriteLine(a[0].Count);
  end Main;
end Program;
