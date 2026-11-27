//! case: s28_3_9911
//! doc: spec
//! section: 28.3
//! title: an int array literal whose third element throws is never built and the catch runs once per pass
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding
//! cites: 28.3, 28.9, 28.11
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9552 review (r43-rev-m247-9552, probes/p15_int_throw). A collection literal whose
//!   later element throws leaves the element it had already stored as an already-produced unconsumed
//!   temporary, which unwinding disposes (28.3). The third element throws, so the literal never completes and the catch adds 1 per pass: 200. The corpus runner has no leak leg, so this row pins
//!   the control flow; the leak itself is pinned by the fix's checked gtest rows.
module Conf;


public class Program
  static method BoomI(): int
    throw new Exception("boom");
  end BoomI;

  static method BoomS(): string
    throw new Exception("boom");
  end BoomS;

  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      try
        var l: Array<int> := [1, 2, BoomI()];
        c := c + l.Count;
      catch
        var e: Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
