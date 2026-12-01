//! case: s5_1_9938
//! doc: spec
//! section: 5.1
//! title: a Type is not implicitly converted to a string parameter
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 22.5
//! expect: reject
//! diagnostic: implicitly
//! issue: 10024
//! notes: Harvested from the #10024 review (rev-c20, probe d_builtin_type_reject_param; written
//!   fresh from 5.1). Type is a standard-library class (stdlib 2.13, sealed). The rule holds at each
//!   conversion site, and an argument is one: `Take(t)` needs Type -> string, a conversion no row of
//!   5.1 gives (a class converts to its base classes, Object and the interfaces it implements, and
//!   string is none of them). Admitting twin: s5_1_9941.
module Conf;
// trace: Take's parameter is a string and t is a Type; the call needs Type -> string, which 5.1 does not
// trace: give, so the argument is rejected at the call

public class Program
  public static method Take(s: string): int
    return 1;
  end Take;

  public static method F(t: Type): int
    return Take(t);
  end F;

  public static method Main()
  end Main;
end Program;
