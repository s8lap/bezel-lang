//! case: s28_3_1_9992
//! doc: spec
//! section: 28.3.1
//! title: one owned local consumed by two owning literals is rejected at the second
//! rule: a later read is an error until reassigned
//! cites: 28.3.1, 15.4
//! expect: reject
//! diagnostic: moved out
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe b10_two_literals_same). K3.1
//!   names an owning-collection literal slot a consuming store with no marker; each loop
//!   iteration would double-free the element if the literal left p owned. Accepting twin
//!   s28_3_1_9993 gives the second literal its own local.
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
      using var a: OwningArray<Pt> := [p];
      using var b: OwningArray<Pt> := [p];
      acc := acc + a.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
