//! case: s28_3_9913
//! doc: spec
//! section: 28.3
//! title: a finally clause around a throwing array literal runs once per pass alongside the catch
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding
//! cites: 28.3, 28.9, 28.11
//! expect: run
//! stdout: 200200
//! notes: Harvested from the #9552 review (r43-rev-m247-9552, probes/p07_finally). The literal `[s, BoomS()]`
//!   throws after storing `s`; the inner finally adds 1000 and the outer catch adds 1 per pass:
//!   1001 x 200 = 200200.
module Conf;

public class Program
  static method BoomS(): string
    throw new Exception("boom");
  end BoomS;

  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      try
        try
          var s := $"s-{i}";
          var l: Array<string> := [s, BoomS()];
          c := c + l.Count;
        finally
          c := c + 1000;
        end try;
      catch
        var e: Exception => do c := c + 1; end,
      end try;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
