//! case: s28_3_1_9995
//! doc: spec
//! section: 28.3.1
//! title: an owned local declared outside a loop is consumed and reassigned on every iteration
//! rule: a later read is an error until reassigned
//! cites: 28.3.1, 15.4
//! expect: run
//! stdout: 200
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe b03_loop_reassign). K3.1
//!   names an owning-collection literal slot a consuming store with no marker; each loop
//!   iteration would double-free the element if the literal left p owned. The loop-carried p is
//!   moved-from after the literal and reassigned before the next iteration reads it.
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
    var p := new Pt(0);
    for var i in 0 ..< 200 do
      using var arr: OwningArray<Pt> := [p];
      acc := acc + arr.Count;
      p := new Pt(i);
    end for;
    p.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
