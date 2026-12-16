//! case: s14_5_6002
//! doc: spec
//! section: 14.5
//! title: a SelectMany selector that returns an Array flattens it
//! rule: the unique instantiation of `G` that the argument's type implements or extends
//! cites: 5, 27.3
//! expect: run
//! output: 3
//!   1
//!   2
//! notes: Harvested from the #10579 review (rev-m03, producer probe l5_10580). The accepting twin of s14_5_6001: the
//!   smallest legal edit makes the selector return an Array<int>, which reaches the unique IEnumerable<int>.
module Conf;
// trace: Each element x yields the one-element Array [x]; flattening [3, 1, 2] in order prints 3, 1, 2, one per line.

public class Program
  public static method Main()
    using var a: Array<int> := [3, 1, 2];
    using var q := a.SelectMany(lambda(x: int) => do
      var inner: Array<int> := [x];
      return inner;
    end);
    for var s in q do
      Console.WriteLine(s);
    end for;
  end Main;
end Program;
