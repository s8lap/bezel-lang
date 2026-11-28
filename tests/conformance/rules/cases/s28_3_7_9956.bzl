//! case: s28_3_7_9956
//! doc: spec
//! section: 28.3.7
//! title: a closure that stores a captured owned parameter into an owning literal is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9715
//! notes: Harvested from the #9715 review (a10_owned_param_captured). The captured binding is an `owned`
//!   parameter of the enclosing body, which the rule names alongside owned locals.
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
  public static method Helper(p: owned Pt): int
    var f := lambda() => Program.Take([p]);
    return f();
  end Helper;
  public static method Main()
    Console.WriteLine(Program.Helper(new Pt(3)));
  end Main;
end Program;
