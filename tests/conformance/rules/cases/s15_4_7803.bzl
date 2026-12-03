//! case: s15_4_7803
//! doc: spec
//! section: 15.4
//! title: a literal as a method argument with a member read on the call result is admitted (#10154)
//! rule: A collection literal has no standalone type.
//! cites: 15.4
//! expect: run
//! output: 3
//!   3
module Conf;

public class C
  public static method Take(xs: Array<int>): int => xs.Count;
  public static method Main()
    Console.WriteLine(Take([1, 2, 3]).ToString());
    var n := Take([4, 5]) + 1;
    Console.WriteLine(n.ToString());
  end Main;
end C;
