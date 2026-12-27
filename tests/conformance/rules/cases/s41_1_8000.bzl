//! case: s41_1_8000
//! doc: spec
//! section: 41.1
//! title: a copy is rejected where one arm of its receiver is a call
//! rule: Where an `if`, `??` or `case` expression gives the temporary, one arm that may own its
//!   elements is enough.
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    var n := Rows().Count;
    using var a := (if n > 0 then Rows() else new Array<Array<int>>()).ToArray();
    Console.WriteLine(a.Count);
  end Main;
end Program;
