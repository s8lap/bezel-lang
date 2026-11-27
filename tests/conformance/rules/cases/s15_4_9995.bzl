//! case: s15_4_9995
//! doc: spec
//! section: 15.4
//! title: an OwningLinkedList literal consumes an owned local
//! rule: ownership transfers from each expression into the constructed collection
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 200
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe a20_linkedlist). K3.1 names
//!   an owning-collection literal slot a consuming store with no marker; each loop iteration
//!   would double-free the element if the literal left p owned. The spec states the owning-target
//!   rule uniformly for the six owning collections.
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
      using var c: OwningLinkedList<Pt> := [p];
      acc := acc + c.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
