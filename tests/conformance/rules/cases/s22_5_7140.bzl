//! case: s22_5_7140
//! doc: spec
//! section: 22.5
//! title: a named argument that names no parameter of a stdlib generic factory is refused
//! rule: public static method FromResult<T>(value: T): Task<T>;
//!   ... Each supplied argument binds exactly one parameter and each parameter is bound by
//!   at most one supplied argument
//! cites: 22.5, 6.7
//! expect: reject
//! diagnostic: has no parameter named
//! issue: 11466
//! notes: Harvested from the #11466 review's corpus-candidates
//!   (i022_from_result_unknown_name). The stdlib declares
//!   `public static method FromResult<T>(value: T): Task<T>;` (stdlib §6.7),
//!   so the supplied argument binds no parameter, and the call is refused
//!   where it names the parameter. The accepting twin s22_5_7139 is the
//!   same call naming the declared parameter `value`.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    using var t := Task.FromResult<int>(bogus := 42);
    Console.WriteLine(t.Result);
    return 0;
  end Main;
end Program;
