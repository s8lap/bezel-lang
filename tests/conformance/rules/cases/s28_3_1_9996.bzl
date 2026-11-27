//! case: s28_3_1_9996
//! doc: spec
//! section: 28.3.1
//! title: an owned local consumed by an owning literal on both branches of an if is moved at the join
//! rule: ownership transfers from each expression into the constructed collection
//! cites: 28.3.1, 15.4
//! expect: run
//! stdout: 200
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe b02_both_branches). K3.1
//!   names an owning-collection literal slot a consuming store with no marker; each loop
//!   iteration would double-free the element if the literal left p owned. Each branch consumes p
//!   exactly once; p is not read after the join.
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
      if i mod 2 = 0 then
        using var a: OwningArray<Pt> := [p];
        acc := acc + a.Count;
      else
        using var b: OwningArray<Pt> := [p];
        acc := acc + b.Count;
      end if;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
