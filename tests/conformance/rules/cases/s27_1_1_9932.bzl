//! case: s27_1_1_9932
//! doc: spec
//! section: 27.1.1
//! title: a capturing lambda forwarded by a generic identity method keeps its captured value
//! rule: the value is the same function object viewed at a compatible function type
//! cites: 27.1.1, 27.5
//! expect: run
//! stdout: 20300
//! notes: Harvested from the #9592 / #9593 review (r43-rev-m252-ff1, d_lambda_capture). q is the same
//!   closure as r, so q(1) = 1 + k = i + 2 where k = i + 1. The sum over i in 0..199 is 19900 + 400 =
//!   20300. Leak-only fix: only the printed total is pinned.
module Conf;

public class Program
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var k := i + 1;
      var r: (int) -> int := lambda(x) => x + k;
      var q := GenA(r);
      t := t + q(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
