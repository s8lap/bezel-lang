//! case: s28_3_9908
//! doc: spec
//! section: 28.3
//! title: both arms of an if statement consuming the owned local into a literal call argument are accepted
//! rule: the read transfers ownership out of `x` and `x` takes the
//! cites: 28.3, 28.3.4, 28.3.1
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9579 review (r43-rev-c129-9579-ff, t05_cond_arm). Each branch consumes `p` at
//!   most once and neither reads it afterwards, so the join is moved-from on both paths. `k > 1` holds, so
//!   the first arm prints Take's result, 1.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Take(x: owned OwningArray<Pt>): int
    using var h := move x;
    return h.Count;
  end Take;

  public static method Main(): int
    var k := 3;
    var p := new Pt(1);
    if k > 1 then
      Console.WriteLine(Program.Take([p]));
    else
      _ := Program.Take([p]);
    end if;
    return 0;
  end Main;
end Program;
