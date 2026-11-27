//! case: s27_1_1_9930
//! doc: spec
//! section: 27.1.1
//! title: a generic method returning the first of two function-value arguments keeps the chosen object
//! rule: the value is the same function object viewed at a compatible function type
//! cites: 27.1.1, 27.7
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9592 / #9593 review (r43-rev-m252-ff1, m_two_closures). Pick returns its
//!   first argument r, the same function object (P), so q(1) = P(1) = 2 and the 200 iterations total
//!   400. Leak-only fix: only the printed total is pinned.
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method Q(x: int): int => x + 2;
  static method Pick<T>(f: T, g: T): T
    var x := f;
    return x;
  end Pick;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var r: (int) -> int := P;
      var s: (int) -> int := Q;
      var q := Pick(r, s);
      t := t + q(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
