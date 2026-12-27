//! case: s9_7_7954
//! doc: spec
//! section: 9.7
//! title: a record may not be built from a span over a temporary array
//! rule: `new Reader(Make().AsSpan())` because the span borrows from a temporary
//! cites: 9.7, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 11615
module Conf;

public record Window(S: ArraySpan<int>);

public class Program
  static method Make(): owned Array<int> => [4, 5];

  public static method Main()
    var w := new Window(Make().AsSpan());
    Console.WriteLine(w.S[1]);
  end Main;
end Program;
