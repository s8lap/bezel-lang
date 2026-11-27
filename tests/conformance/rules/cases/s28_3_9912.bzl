//! case: s28_3_9912
//! doc: spec
//! section: 28.3
//! title: an owning-array literal whose third element throws is never built and the catch runs once
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding
//! cites: 28.3, 28.9, 28.11
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9552 review (r43-rev-m247-9552, probes/p16_owning), the exactly-once owning
//!   twin of the string cases. Two fresh `R` objects are produced and stored, then `BoomR()` throws;
//!   unwinding disposes the two temporaries once each and the literal never completes, so the catch adds 1
//!   per iteration: 200.
module Conf;

public class R
  public V: int := 0;
end R;

public class Program
  static method BoomR(): owned R
    throw new Exception("boom");
  end BoomR;

  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      try
        var l: OwningArray<R> := [new R(), new R(), BoomR()];
        c := c + l.Count;
      catch
        var e: Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
