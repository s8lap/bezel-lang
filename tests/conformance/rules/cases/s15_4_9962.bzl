//! case: s15_4_9962
//! doc: spec
//! section: 15.4
//! title: a nested OwningArray literal: the inner fresh nodes belong to the owning slots
//! rule: an element consumed by an owned ingress position inside the literal leaves the aggregate at
//!   construction — the owning collection's cascade owns it.
//! cites: 15.4, 28.3.4
//! expect: run
//! output: 100
//! issue: 8498
//! notes: One inner array per outer literal, so Count is 1 each iteration.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Take(owned x: OwningArray<OwningArray<Pt>>): int
    using var hold := move x;
    return hold.Count;
  end Take;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 100 do
      var arr: OwningArray<OwningArray<Pt>> := [[new Pt(1), new Pt(2)]];
      acc := acc + Program.Take(move arr);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
