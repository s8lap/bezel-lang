//! case: s15_4_9998
//! doc: spec
//! section: 15.4
//! title: an owned parameter named in an owning literal is consumed
//! rule: ownership transfers from each expression into the constructed collection
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 200
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe a15_owned_param). K3.1 names
//!   an owning-collection literal slot a consuming store with no marker; each loop iteration
//!   would double-free the element if the literal left p owned. The owned parameter is read only
//!   by the literal.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Param(owned x: Pt): int
    using var arr: OwningArray<Pt> := [x];
    return arr.Count;
  end Param;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      acc := acc + Program.Param(new Pt(1));
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
