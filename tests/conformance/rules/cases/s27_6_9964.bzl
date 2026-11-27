//! case: s27_6_9964
//! doc: spec
//! section: 27.6
//! title: `?.` method reference whose target names no overload by parameter type is rejected
//! rule: The compiler selects the overload whose parameter types and return type unify with the
//!   target's parameter and return types under the standard implicit-conversion rules
//! cites: 27.6, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the #9614 review (r43-rev-m255-9614, b_nofit_bool). The first reference, at
//!   `((int) -> int)?`, is the accepting twin: it selects M(int). The second names `(bool) -> int`: no
//!   overload unifies, because a bool converts implicitly to neither int nor string (5.1), so no
//!   overload is selected and the reference is an error, as the dot spelling is.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public method M(s: string): int => 100;
  public constructor() end constructor;
end Hx;

public class Program
  public static method Main(): int
    using var h := new Hx();
    var hn: Hx? := h;
    var ok: ((int) -> int)? := hn?.M;
    var q: ((bool) -> int)? := hn?.M;
    return 0;
  end Main;
end Program;
