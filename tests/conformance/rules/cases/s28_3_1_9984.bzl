//! case: s28_3_1_9984
//! doc: spec
//! section: 28.3.1
//! title: a consume in a case scrutinee is disposed once and the arm is chosen by its result
//! rule: the holder carries the disposal obligation: dispose exactly once, on every path
//! cites: 28.3.1, 28.3.3, 28.3
//! expect: run
//! output: 10
//!   10
//!   10
//!   10
//!   4
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p52_case_scrutinee_consume). Cnt returns 1
//!   every time, so the first arm is chosen four times; p is consumed in every iteration and
//!   destroyed once each.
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
      Console.WriteLine((case Program.Cnt([p]) of 1 => 10, _ => 20));
    end;
    Console.WriteLine(Pt.Freed);
  end Main;
end Program;
