//! case: s28_3_1_9994
//! doc: spec
//! section: 28.3.1
//! title: an owned local consumed by an owning literal may be reassigned and read again
//! rule: a later read is an error until reassigned
//! cites: 28.3.1, 15.4
//! expect: run
//! stdout: 1200
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe a16_reassign_after). K3.1
//!   names an owning-collection literal slot a consuming store with no marker; each loop
//!   iteration would double-free the element if the literal left p owned. Per iteration: Count 1
//!   plus the reassigned p.v 5 is 6, times 200 is 1200. The read after reassignment is the
//!   admitting twin of s28_3_1_9990.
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
      using var arr: OwningArray<Pt> := [p];
      p := new Pt(5);
      acc := acc + arr.Count + p.v;
      p.Dispose();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
