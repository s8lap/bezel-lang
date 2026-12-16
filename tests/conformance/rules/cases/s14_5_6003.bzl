//! case: s14_5_6003
//! doc: spec
//! section: 14.5
//! title: a SelectMany selector returning a two-element Array per element flattens them all
//! rule: the unique instantiation of `G` that the argument's type implements or extends
//! cites: 5, 27.3
//! expect: run
//! stdout: 6
//! notes: Harvested from the #10579 review (rev-m03, reviewer probe m3_10579_array_selector). A second admitting
//!   shape: the selector's array has more than one element.
module Conf;
// trace: a = [1, 2]; the selector yields [x, x] for each x, flattening to 1, 1, 2, 2; the sum is 6.

public class Program
  public static method Main()
    using var a: Array<int> := [1, 2];
    using var q := a.SelectMany(lambda(x: int) => do
      var inner: Array<int> := [x, x];
      return inner;
    end);
    var total := 0;
    for var v in q do
      total := total + v;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
