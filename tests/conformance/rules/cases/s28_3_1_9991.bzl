//! case: s28_3_1_9991
//! doc: spec
//! section: 28.3.1
//! title: one owned local named in two inner literals of a nested owning literal is rejected at the second
//! rule: a later read is an error until reassigned
//! cites: 28.3.1, 15.4
//! expect: reject
//! diagnostic: moved out
//! issue: 9460
//! notes: Harvested from the #9460 review (r43-rev-m236-9460, probe a07b_nested_dup). K3.1 names
//!   an owning-collection literal slot a consuming store with no marker; each loop iteration
//!   would double-free the element if the literal left p owned. Differs from s15_4_9991 only in
//!   naming p twice where the twin names p and q.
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
      using var arr: OwningArray<OwningArray<Pt>> := [[p], [p]];
      acc := acc + arr.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
