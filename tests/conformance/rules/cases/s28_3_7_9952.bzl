//! case: s28_3_7_9952
//! doc: spec
//! section: 28.3.7
//! title: the consume under a null-conditional call inside a closure is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9715
//! notes: Harvested from the #9715 review (u08_nullcond). The owning literal is an argument of a
//!   null-conditional call; the consume of p is still a consume of a captured owned binding.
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
    var p := new Pt(8);
    var o: Program? := new Program();
    var f := lambda() => (o?.M([p])) ?? 0;
    Console.WriteLine(f());
  end Main;
end Program;
