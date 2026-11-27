//! case: s27_1_1_9931
//! doc: spec
//! section: 27.1.1
//! title: a function value forwarded by a generic identity method is returned from its creator and
//!   called
//! rule: the value is the same function object viewed at a compatible function type
//! cites: 27.1.1, 27.7, 27.5
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9592 / #9593 review (r43-rev-m252-ff1, o_return_bound). g is the same
//!   function object as P, so g(1) = 2; g2 captures q (the same object) and adds 1, so g2(1) = 3; 5 per
//!   iteration, 1000 over 200. The function value outlives Mk's frame because a function value is
//!   runtime-managed (28.9).
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;
  static method Mk(): (int) -> int
    var r: (int) -> int := P;
    var q := GenA(r);
    return q;
  end Mk;
  static method Mk2(): (int) -> int
    var r: (int) -> int := P;
    var q := GenA(r);
    return lambda(x) => q(x) + 1;
  end Mk2;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var g := Mk();
      t := t + g(1);
      var g2 := Mk2();
      t := t + g2(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
