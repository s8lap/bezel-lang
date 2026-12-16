//! case: s14_5_6004
//! doc: spec
//! section: 14.5
//! title: a SelectMany selector over a type-parameter element that returns an Array is admitted
//! rule: the unique instantiation of `G` that the argument's type implements or extends
//! cites: 5, 26.4
//! expect: run
//! stdout: 2
//! notes: Harvested from the #10579 review (rev-m03, reviewer probe m3_10579_generic_selector, the repaired form of
//!   the producer's l5_10584, which named a local `out`, a reserved keyword). The element type is a method-level
//!   type parameter, so the selector's parameter slot is T while its return slot reaches IEnumerable<int>.
module Conf;
// trace: H<int> over [7, 9]: the selector yields the one-element Array [1] for each of the two elements; flattening
// gives 1, 1 and the sum is 2.

public class Program
  public static method H<T>(a: Array<T>): int
    var sum := 0;
    for var v in a.SelectMany(lambda(x: T) => do
      var inner: Array<int> := [1];
      return inner;
    end) do
      sum := sum + v;
    end for;
    return sum;
  end H;

  public static method Main()
    using var a := new Array<int>();
    a.Add(7);
    a.Add(9);
    Console.WriteLine(H(a));
  end Main;
end Program;
