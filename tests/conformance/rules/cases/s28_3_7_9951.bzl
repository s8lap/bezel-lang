//! case: s28_3_7_9951
//! doc: spec
//! section: 28.3.7
//! title: the same consume as a method-call argument on a captured receiver is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9715
//! notes: Harvested from the #9715 review (u01_method_call_captured). Method-call receiver arm of the same
//!   consume; the receiver o is a plain captured local.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public method M(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end M;
  public static method Main()
    var o := new Program();
    var p := new Pt(2);
    var f := lambda() => o.M([p]);
    Console.WriteLine(f());
  end Main;
end Program;
