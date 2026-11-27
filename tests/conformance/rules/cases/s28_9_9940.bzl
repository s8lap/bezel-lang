//! case: s28_9_9940
//! doc: spec
//! section: 28.9
//! title: a function value passed to a call whose next argument throws is released without a fault,
//!   200x
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 28.3, 27.5
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9516 review (r43-rev-m215-9516, probe a4). In Three(P, P, Boom()) the
//!   method references are function values backed by runtime-managed closure objects, and the third
//!   argument throws before the call happens. Each of the 200 attempts is caught (+1) and the program
//!   prints 200: the already-formed argument values are released exactly once, with no crash.
module Conf;

public class R
  public V: int := 0;
  public static _n: int := 0;
  destructor R._n := R._n + 1; end destructor;
end R;

public class Program
  static method P(i: int): int => i;
  static method G(i: int): int => i * 2;

  static method Boom(): (int) -> int
    throw new Exception("boom");
  end Boom;

  static method Mid(): (int) -> int
    return Boom();
  end Mid;

  static method Two(a: (int) -> int, b: (int) -> int): int
    return a(1) + b(2);
  end Two;

  static method Three(a: (int) -> int, b: (int) -> int, c: (int) -> int): int
    return a(1) + b(2) + c(3);
  end Three;

  static method TwoThrow(a: (int) -> int, b: (int) -> int): int
    var x := a(1);
    throw new Exception("late");
  end TwoThrow;

  static method Mk(a: (int) -> int, b: (int) -> int): (int) -> int
    var x := a(1) + b(1);
    return P;
  end Mk;

  static method Outer(): int
    using var r := new R();
    var q := new R();
    return Two(P, Boom()) + r.V + q.V;
  end Outer;

  public static method Main()
    var c := 0;
    for var i in 0 ..< 200 do
      try
        c := c + Three(P, P, Boom());
      catch
        Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
end Main;
end Program;
