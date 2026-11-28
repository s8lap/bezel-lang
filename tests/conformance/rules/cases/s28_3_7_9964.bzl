//! case: s28_3_7_9964
//! doc: spec
//! section: 28.3.7
//! title: a closure that assigns a captured owned local into an owning array variable is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, u09_assign_untyped_target_after_dispose).
//!   The assignment RHS, not an initializer: the empty literal in the declaration consumes nothing,
//!   and the store into xs consumes p.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var p := new Pt(2);
    var f := lambda() => do
      var xs: OwningArray<Pt> := [];
      xs := [p];
      using var h := move xs;
      return h.Count;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
