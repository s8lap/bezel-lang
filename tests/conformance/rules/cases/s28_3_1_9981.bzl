//! case: s28_3_1_9981
//! doc: spec
//! section: 28.3.1
//! title: a consume inside an interpolation hole's if-expression is disposed once on each path
//! rule: the holder carries the disposal obligation: dispose exactly once, on every path
//! cites: 28.3.1, 28.3.3, 28.3
//! expect: run
//! output: n=1
//!   n=0
//!   n=1
//!   n=0
//!   4
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p12_interp). Each of the four iterations
//!   consumes p on the even ones only, and Freed counts the destructor runs after the loop: four Pt,
//!   four destructor runs, whichever path ran.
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
      Console.WriteLine($"n={(if b then Program.Cnt([p]) else 0)}");
    end;
    Console.WriteLine(Pt.Freed);
  end Main;
end Program;
