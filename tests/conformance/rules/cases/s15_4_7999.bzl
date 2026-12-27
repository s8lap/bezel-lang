//! case: s15_4_7999
//! doc: spec
//! section: 15.4
//! title: CopyTo from a span over a fresh array of arrays is rejected
//! rule: The same holds for `CopyFrom` and `CopyTo` between spans, where the source span views
//!   such a temporary.
//! cites: 15.4, 41.1
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    using var d: Array<int> := [0];
    using var ws := new Array<Array<int>>(2, d);
    Rows().AsSpan().CopyTo(ws.AsSpan());
    Console.WriteLine(ws[0].Count);
  end Main;
end Program;
