//! case: s27_6_9965
//! doc: spec
//! section: 27.6
//! title: `?.` method reference whose target names no overload by return type is rejected
//! rule: The compiler selects the overload whose parameter types and return type unify with the
//!   target's parameter and return types under the standard implicit-conversion rules
//! cites: 27.6, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the #9614 review (r43-rev-m255-9614, b_nofit_ret). The first reference, at
//!   `((string) -> int)?`, is the accepting twin: it selects M(string). The second names `(int) ->
//!   string`: M(int) returns int and an int converts implicitly to no string (5.1), and M(string) takes
//!   a string where the target hands an int, so no overload unifies with the target's parameter and
//!   return types.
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
    var ok: ((string) -> int)? := hn?.M;
    var q: ((int) -> string)? := hn?.M;
    return 0;
  end Main;
end Program;
