//! case: s28_3_7_9950
//! doc: spec
//! section: 28.3.7
//! title: a closure that passes a captured owned local as an owning-array literal element is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9715
//! notes: Harvested from the #9715 review (r43-rev-c184-9715, u07_issue). The marker-free literal element
//!   store is the K3.1 consume of p; p is captured, so the closure may not consume it. The accepting
//!   twin is s15_4_9966 (p declared inside the closure).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Take;
  public static method Main()
    var p := new Pt(8);
    var f := lambda() => Program.Take([p]);
    Console.WriteLine(f());
  end Main;
end Program;
