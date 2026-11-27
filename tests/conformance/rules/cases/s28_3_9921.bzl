//! case: s28_3_9921
//! doc: spec
//! section: 28.3
//! title: owned locals live at an unwinding throw are each disposed once beside a function value, 200x
//! rule: Exceptions therefore do not produce leaks even under a plain `var`
//! cites: 28.3, 28.3.10, 28.9
//! expect: run
//! output: 200
//!   400
//! notes: Harvested from the #9516 review (r43-rev-m215-9516, probe d1). Outer holds a using var r and
//!   a plain var q, both owned R instances, and then calls Two(P, Boom()), which throws. Exception-path
//!   discharge disposes every owned local that is live when the exception propagates, using var or
//!   plain var alike, so each of the 200 calls runs two destructors: 200 catches and 400 destructions,
//!   with no crash from a function value formed in the abandoned call.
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
        c := c + Outer();
      catch
        Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
    Console.WriteLine(R._n);
end Main;
end Program;
