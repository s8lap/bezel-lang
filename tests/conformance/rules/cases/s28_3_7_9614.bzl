//! case: s28_3_7_9614
//! doc: spec
//! section: 28.3.7
//! title: move of the owned OwningArray.PopAt result is admitted
//! rule: adopts owned state from the marked transfer, exactly as it would from a fresh producer
//! cites: 28.3.7, 28.3.4
//! expect: run
//! stdout: 200
//! issue: 9711
//! notes: Harvested from the #9711 review (the PopAt control). Stdlib 4.5 declares PopAt(index: int): owned T,
//!   "removes and returns owned"; the popped element is the owner and `move` of it is the sanctioned transfer. Each pass
//!   pops Pt(1), 200x.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
      var b := xs.PopAt(0);
      using var y := move b;
      sum += y.v;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
