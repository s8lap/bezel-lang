//! case: s28_3_7_9954
//! doc: spec
//! section: 28.3.7
//! title: a captured owned local beside a fresh element in an owning literal is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9715
//! notes: Harvested from the #9715 review (u06 multi-element). The fresh element is fine; the captured p
//!   is the consume. Only the p element is an error ground.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(owned xs: OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Take;
  public static method Main()
    var p := new Pt(2);
    var f := lambda() => Program.Take([p, new Pt(1)]);
    Console.WriteLine(f());
  end Main;
end Program;
