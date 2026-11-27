//! case: s28_9_9941
//! doc: spec
//! section: 28.9
//! title: a throw two frames deep after a function-value argument formed is caught cleanly, 200x
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 28.3, 27.5
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9516 review (r43-rev-m215-9516, probe a6). Two(P, Mid()) evaluates Mid(),
//!   which returns Boom(), which throws; the function value for P was already formed. The exception
//!   propagates through two frames and is caught in Main on every iteration: 200.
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
        c := c + Two(P, Mid());
      catch
        Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
end Main;
end Program;
