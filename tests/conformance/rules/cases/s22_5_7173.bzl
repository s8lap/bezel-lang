//! case: s22_5_7173
//! doc: spec
//! section: 22.5
//! title: a stdlib generic factory naming the same parameter twice is refused
//! rule: public static method FromResult<T>(value: T): Task<T>;
//!   ... Each supplied argument binds exactly one parameter and each parameter is
//!   bound by at most one supplied argument … is a compile error at the call naming
//!   that parameter
//! cites: 22.5, 6.7
//! expect: reject
//! diagnostic: bound more than once
//! issue: 11466
//! notes: Harvested from the #11466 review's corpus-candidates
//!   (i013_delay_same_name_twice). The stdlib declares
//!   `public static method FromResult<T>(value: T): Task<T>;` (stdlib §6.7),
//!   so the two supplied arguments name the same parameter and that
//!   parameter is bound by two of them, which the rule forbids: the second
//!   naming is a compile error at the call naming that parameter. The
//!   corpus's own rows at this rule are s22_5_6301 and s22_5_7010 (a named
//!   argument that names no parameter, at the built-in console) and
//!   s22_5_7039 (the same parameter named twice, at a user method); this row
//!   is the same rule at a stdlib generic factory.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    using var t := Task.FromResult<int>(value := 1, value := 2);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
