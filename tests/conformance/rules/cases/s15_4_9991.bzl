//! case: s15_4_9991
//! doc: spec
//! section: 15.4
//! title: a nested OwningArray literal of two distinct owned locals consumes both
//! rule: ownership transfers from each expression into the constructed collection
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 400
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe a07_nested). K3.1 names an
//!   owning-collection literal slot a consuming store with no marker; each loop iteration would
//!   double-free the element if the literal left p owned. The outer array holds two inner arrays:
//!   Count 2 per iteration. Accepting twin of s28_3_1_9991.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var p := new Pt(1);
      var q := new Pt(2);
      using var arr: OwningArray<OwningArray<Pt>> := [[p], [q]];
      acc := acc + arr.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
