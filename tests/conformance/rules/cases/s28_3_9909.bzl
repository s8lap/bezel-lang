//! case: s28_3_9909
//! doc: spec
//! section: 28.3
//! title: a string literal element whose later sibling throws leaves the literal unbuilt
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding
//! cites: 28.3, 28.9, 28.11
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9552 review (r43-rev-m247-9552, probes/p03_str_first_throws). A collection literal whose
//!   later element throws leaves the element it had already stored as an already-produced unconsumed
//!   temporary, which unwinding disposes (28.3). Element 0 throws before the literal exists, so the `c + l.Count` is never reached and the catch adds 1 per iteration: 200. The corpus runner has no leak leg, so this row pins
//!   the control flow; the leak itself is pinned by the fix's checked gtest rows.
module Conf;


public class Program
  static method BoomS(): string
    throw new Exception("boom");
  end BoomS;

  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      try
        var s := $"s-{i}";
        var l: Array<string> := [BoomS(), s];
        c := c + l.Count;
      catch
        var e: Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
