//! case: s28_3_1_9985
//! doc: spec
//! section: 28.3.1
//! title: a consume in an if-expression condition is disposed once on every path
//! rule: the holder carries the disposal obligation: dispose exactly once, on every path
//! cites: 28.3.1, 28.3.3, 28.3
//! expect: run
//! output: 1
//!   1
//!   1
//!   1
//!   4
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p53_if_cond_consume_both). Cnt returns 1
//!   every time, so each line is 1; each Pt is destroyed once.
module Conf;

public class Pt
  public static Freed: int := 0;
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  destructor Pt.Freed := Pt.Freed + 1; end destructor;
end Pt;

public class Program
  public static method Cnt(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Cnt;
  public static method Main()
    for var i in 0..<4 do
      var p := new Pt(i);
      var b := i mod 2 = 0;
      Console.WriteLine((if Program.Cnt([p]) > 0 then 1 else 0));
    end;
    Console.WriteLine(Pt.Freed);
  end Main;
end Program;
