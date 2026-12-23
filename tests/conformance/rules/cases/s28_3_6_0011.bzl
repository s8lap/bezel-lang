//! case: s28_3_6_0011
//! doc: spec
//! section: 28.3.6
//! title: a static method may lend a span over its argument
//! rule: each borrow it carries meets clause 2's test, and the result carries at the call the sources stated above
//! cites: 28.3.6, 9.7
//! expect: run
//! output: 7
//!   2
//! issue: 3054
module Conf;

public class Program
  public static method Rest(s: Span<int>): Span<int> => s.Slice(1, s.Length - 1);
  public static method Main()
    using var b := new OwningBuffer<int>(3);
    b[1] := 7;
    var r := Rest(b.AsSpan());
    Console.WriteLine(r[0]);
    Console.WriteLine(r.Length);
  end Main;
end Program;
