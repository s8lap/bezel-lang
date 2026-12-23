//! case: s28_3_6_0012
//! doc: spec
//! section: 28.3.6
//! title: a span lent by a static method freezes the buffer it was taken over
//! rule: the result carries at the call the sources stated above
//! cites: 28.3.6, 9.7, 28.3.9
//! expect: reject
//! diagnostic: `b`
//! issue: 3054
module Conf;

public class Program
  public static method Rest(s: Span<int>): Span<int> => s.Slice(1, s.Length - 1);
  public static method Keep(owned b: OwningBuffer<int>) => b.Dispose();
  public static method Main()
    var b := new OwningBuffer<int>(3);
    var r := Rest(b.AsSpan());
    Keep(move b);
    Console.WriteLine(r.Length);
  end Main;
end Program;
