//! case: s15_4_9992
//! doc: spec
//! section: 15.4
//! title: an owning literal mixing named owned locals with a fresh element consumes the locals
//! rule: ownership transfers from each expression into the constructed collection
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 800
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe a13_multi). K3.1 names an
//!   owning-collection literal slot a consuming store with no marker; each loop iteration would
//!   double-free the element if the literal left p owned. Four elements per iteration.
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
      var r := new Pt(3);
      using var arr: OwningArray<Pt> := [p, new Pt(9), q, r];
      acc := acc + arr.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
