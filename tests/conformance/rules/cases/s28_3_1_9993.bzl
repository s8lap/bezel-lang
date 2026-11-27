//! case: s28_3_1_9993
//! doc: spec
//! section: 28.3.1
//! title: two owning literals each consuming a distinct owned local are admitted
//! rule: ownership transfers from each expression into the constructed collection
//! cites: 28.3.1, 15.4
//! expect: run
//! stdout: 400
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe b10_two_literals_same, twin
//!   built here). K3.1 names an owning-collection literal slot a consuming store with no marker;
//!   each loop iteration would double-free the element if the literal left p owned. Count 1 + 1
//!   per iteration.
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
      using var a: OwningArray<Pt> := [p];
      using var b: OwningArray<Pt> := [q];
      acc := acc + a.Count + b.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
